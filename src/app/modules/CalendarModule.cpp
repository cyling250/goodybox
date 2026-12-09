#include "CalendarModule.h"

#include "app/AppServices.h"
#include "ui/calendar/CalendarPanel.h"
#include "ui/calendar/TodoAlertDialog.h"

#include <QAction>
#include <QDateTime>
#include <QGuiApplication>
#include <QScreen>
#include <QTimer>

namespace goodybox {

void CalendarModule::init(AppServices &services)
{
    // 面板本身很轻（重活：设置/日程 JSON、渲染器资源在 onDutyStarted 懒建），
    // 注入与画布在表面宿主 startDuty——按性能红线 6，启动后延迟一拍再拉起
    m_services = &services;
    Q_ASSERT(services.desktopSurface);
    if (services.desktopSurface) {
        m_panel = new CalendarPanel();
        m_panelId = services.desktopSurface->registerPanel(m_panel);
        // T-062 修复: G-09 上下文原为 desktopSurface（无 parent、活到进程末尾），
        // lambda 捕获模块裸 this——启动后 1.2s 内退出时，事件循环可能在模块析构后
        // 仍处理到期定时器 → 读已析构对象（UB）。上下文改面板：shutdown 先于宿主
        // 析构 delete m_panel，面板亡则回调自动丢弃；面板存活到宿主亡，届时
        // registerPanel 期建立的 surface 回引随宿主同灭，lambda 不再执行
        QTimer::singleShot(1200, m_panel, [panel = m_panel] {
            if (panel && panel->surface())
                panel->surface()->startDuty();
        });
        // T-067：工作摘要查询槽注入（组合根装配序保证 DshModule 先于日历
        // init，槽位已发布）+ 数据变更信号 → 刷新缓存重绘（摘要静默生成后
        // 日历链接自动出现/更新）
        m_panel->setDigestQuery(services.dshDailyDigestPath,
                                services.dshMonthlyDigestPath);
        QObject::connect(&services, &AppServices::dshSummariesChanged, m_panel,
                         [panel = m_panel] {
                             if (panel)
                                 panel->refreshSummaries(true);
                         });

        // ---- 代办提醒控制器（T-088）---- 30s 节拍扫描（性能红线 6：常驻轻
        // 定时器，对齐面板秒级时钟先例；扫描=内存遍历，弹窗才触 UI）。定时器
        // 与回调上下文都挂面板：面板亡则定时器灭、回调丢。启动 3s 后先补扫
        // 一次（应用关停期间错过的提醒在宽限窗内补弹——需求单代决 4）
        m_reminderTimer = new QTimer(m_panel);
        m_reminderTimer->setInterval(30000);
        QObject::connect(m_reminderTimer, &QTimer::timeout, m_panel,
                         [this] { onReminderTick(); });
        m_reminderTimer->start();
        QTimer::singleShot(3000, m_panel, [this] { onReminderTick(); });
    }

    // 能力槽发布：日历设置入口已并入应用设置对话框「桌面日历」页（组合根发布
    // openCalendarSettings），此处只暴露设置页需要回连面板的功能
    services.calendarApplySettings = [this] {
        if (m_panel)
            m_panel->reloadSettings();
    };
    services.calendarOpenSearch = [this] {
        if (m_panel)
            m_panel->searchTasks();
    };
    services.calendarPickDate = [this] {
        if (m_panel)
            m_panel->pickDate();
    };
    services.calendarExportTasks = [this] {
        if (m_panel)
            m_panel->exportTasks();
    };
    services.calendarImportTasks = [this] {
        if (m_panel)
            m_panel->importTasks();
    };

    // 待办云同步读写口（T-130）：同步域读任务库经 prepare（懒载+补 id+拍平
    // ai 外条目），写经 apply（逐条合并+原子落盘+重绘）——写回收敛任务库
    // 属主链路，绝不旁路直写 tasks.json
    services.calendarSyncPrepare = [this] {
        return m_panel ? m_panel->syncPrepare() : QVector<SyncEntry>();
    };
    services.calendarSyncApply = [this](const QVector<SyncItem> &changes) {
        return m_panel ? m_panel->applySyncChanges(changes) : false;
    };

    const auto adjust = [this] {
        if (m_panel)
            m_panel->enterAdjustMode();
    };

    // T-069b 托盘菜单精简：四个日历托盘入口全部撤除，等价入口收进设置页
    //「桌面日历」页——「调整位置和大小」按钮（calendarAdjust）、
    //「启用桌面日历」开关（calendarDutyStopped/calendarSetDuty，桌面表面
    // duty 语义，与原「停用桌面日历」一致）；「显示桌面日历」与设置页既有
    // 「显示日历清单」开关语义重叠、「日历设置」即设置页自身，直接删
    services.calendarAdjust = adjust;
    services.calendarDutyStopped = [this] {
        return m_services && m_services->desktopSurface
                   ? m_services->desktopSurface->isStopped()
                   : false;
    };
    services.calendarSetDuty = [this](bool enable) {
        if (!m_services || !m_services->desktopSurface)
            return;
        if (enable)
            m_services->desktopSurface->resumeDuty();
        else
            m_services->desktopSurface->stopDuty();
    };
}

void CalendarModule::shutdown()
{
    // 撤销发布到 AppServices 的能力槽（析构面板内防悬垂回调）；
    // 注入解除（StopDock）由组合根析构 DesktopSurfaceHost 时统一执行
    if (m_services) {
        m_services->calendarApplySettings = nullptr;
        m_services->calendarOpenSearch = nullptr;
        m_services->calendarPickDate = nullptr;
        m_services->calendarExportTasks = nullptr;
        m_services->calendarImportTasks = nullptr;
        m_services->calendarSyncPrepare = nullptr;   // T-130
        m_services->calendarSyncApply = nullptr;     // T-130
        m_services->calendarAdjust = nullptr;        // T-069b
        m_services->calendarDutyStopped = nullptr;
        m_services->calendarSetDuty = nullptr;
    }
    if (m_reminderTimer) {
        m_reminderTimer->stop();
        m_reminderTimer = nullptr; // 本体随面板析构（parent=面板）
    }
    m_alertQueue.clear();
    m_snoozeUntilMs.clear();
    if (m_services && m_services->desktopSurface && m_panel)
        m_services->desktopSurface->unregisterPanel(m_panelId);
    delete m_panel;
    m_panel = nullptr;
}

// ---- 代办提醒控制器（T-088） ----

// 30s 节拍：扫描到期代办 → 过滤运行时 snooze → 入队弹窗。一次只弹一条
// （需求单代决 9：队列依次弹，不并发轰炸）；上一窗未决时本轮不扫（防同一
// 条目在窗未决期间被重复入队——takeDueTodos 已标 notified，重复扫描返回空）
void CalendarModule::onReminderTick()
{
    if (!m_panel || m_activeAlert)
        return;
    const QDateTime now = QDateTime::currentDateTime();
    const QVector<TodoDue> due = m_panel->takeDueTodos(now);
    const qint64 nowMs = now.toMSecsSinceEpoch();
    for (const TodoDue &d : due) {
        const QString key = CalendarTaskStore::keyFor(d.date) + QLatin1Char('/') + d.id;
        const qint64 until = m_snoozeUntilMs.value(key, 0);
        if (until > 0 && nowMs < until) {
            // 仍在 snooze 窗口：把 takeDueTodos 刚标的 notified 清回去（到期
            // 后下轮扫描还能再次 due；否则 snooze 到点反而永远静默）
            m_panel->snoozeTodo(d.date, d.id);
            continue;
        }
        if (until > 0)
            m_snoozeUntilMs.remove(key); // snooze 到点：解除压制，本轮就弹
        m_alertQueue.append(d);
    }
    showNextAlert();
}

void CalendarModule::showNextAlert()
{
    if (m_activeAlert || m_alertQueue.isEmpty())
        return;
    const TodoDue d = m_alertQueue.takeFirst();
    const QString key = CalendarTaskStore::keyFor(d.date) + QLatin1Char('/') + d.id;

    auto *alert = new TodoAlertDialog(d.date, d.time, d.text, d.remindMinutes);
    // 「标记完成」：面板按条目 id 定点写 done（格子划线即时重绘）
    QObject::connect(alert, &TodoAlertDialog::completed, m_panel, [this, d] {
        if (m_panel)
            m_panel->completeTodo(d.date, d.id);
    });
    // 「稍后 10 分钟」：运行时 snooze（内存表压制 10 分钟；清 notified 让到期
    // 后可再弹）——不改用户存储里的时间与提前量（需求单代决 3）
    QObject::connect(alert, &TodoAlertDialog::snoozed, m_panel,
                     [this, d, key] {
                         m_snoozeUntilMs.insert(
                             key, QDateTime::currentDateTime().addSecs(600).toMSecsSinceEpoch());
                         if (m_panel)
                             m_panel->snoozeTodo(d.date, d.id);
                     });
    // 窗关闭（完成/稍后/关闭/系统层销毁）→ 队列下一窗（queued 一拍，避开支
    // 构中再建窗）
    QObject::connect(alert, &QObject::destroyed, m_panel, [this] {
        m_activeAlert = nullptr;
        QMetaObject::invokeMethod(m_panel, [this] { showNextAlert(); },
                                  Qt::QueuedConnection);
    });
    m_activeAlert = alert;
    // 主屏右下角（逻辑坐标）：Windows 通知区惯例位；多屏机器弹主屏（与
    // CalendarPanel::centerOnPanel 防"弹到副屏"同理）
    if (const QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect avail = screen->availableGeometry();
        alert->move(avail.right() - TodoAlertDialog::kDialogSize.width() - 24,
                    avail.bottom() - TodoAlertDialog::kDialogSize.height() - 24);
    }
    alert->show();
    alert->raise();
    alert->activateWindow();
}

} // namespace goodybox
