#include "MainWindow.h"

#include "CaptureHistoryJob.h"
#include "ExternalSyncWatcher.h"
#include "core/calendar/TodoProposal.h"
#include "ui/calendar/TodoProposalDialog.h"

#include <QApplication>
#include <QDir>
#include <QDesktopServices>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QProgressDialog>
#include <QScreen>
#include <QTimer>
#include <QUrl>

#include "AppServices.h"
#include "core/monitor/MainThreadProbe.h"
#include "core/ocr/RapidOcrService.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "core/update/UpdateChecker.h"
#include "core/update/UpdateDownloader.h"
#include "ui/ThemeColors.h"         // systemSchemeDark（菜单明暗随系统）
#include "ui/theming/FluentTheme.h" // fluentMenuQss/方向（2026-12-10 四方向）
#include "modules/ActivityMonitorModule.h"
#include "modules/AgentInboxModule.h"
#include "modules/AgentOutboxModule.h"
#include "modules/BoxModule.h"
#include "modules/CalendarModule.h"
#include "modules/CaptureModule.h"
#include "modules/GahModule.h"
#include "modules/PinModule.h"
#include "modules/SearchModule.h"
#include "modules/SelectionTranslateModule.h"
#include "modules/sync/SyncModule.h"
#include "ui/settings/SettingsDialog.h"
#include "ui/settings/SyncAccountDialogs.h"
#include "ui/shared/DesktopSurfaceHost.h"

namespace goodybox {

// 装配顺序即生命周期契约：共享服务 → 模块 initAll → 外壳自有菜单项；
// 成员析构逆序保证模块先于服务消亡
MainWindow::MainWindow(QObject *parent)
    : QObject(parent)
{
    // T-068 主线程输入探针（诊断设施）：必须在任何模块装钩子之前建好
    // （探针的心跳与钩子打点都在主线程，见 MainThreadProbe 头注释）。
    // 诊断探针，GOODYBOX_PROBE=1 启用——创建门控在 MainThreadProbe::instance()
    // 内部（自动创建式单例，托盘菜单/F1 mark 也会拉起，仅此处判环境变量
    // 拦不住）；未启用时此处返回 null，零开销。根因定案后随探针一并移除
    MainThreadProbe::instance();
    // 托盘（使用资源图标：Material Design 相机图标，Apache 2.0 许可）
    m_tray = new QSystemTrayIcon(QIcon(":/app_icon.svg"), this);
    m_tray->setToolTip("GoodyBox\n按 F1 截图");

    // QMenu 的父对象只能是 QWidget（本类是纯 QObject），所有权在析构中显式处理；
    // QSystemTrayIcon::setContextMenu 不接管所有权
    m_menu = new QMenu();
    m_menu->setObjectName("TrayMenu");
    m_menu->setTitle("GoodyBox");
    // 托盘菜单接 Fluent QSS（2026-12-10 四方向落地：此前系统原生样式是全应用
    // 唯一死角）。方向随设置（fluentPaletteDirection 缓存口），明暗随系统；
    // 设置保存广播后重取（方向切换即时生效），接线在 m_services 建好之后
    const auto applyTrayMenuStyle = [this] {
        m_menu->setStyleSheet(fluentMenuQss(fluentTheme(uiColorSchemeDark())));
    };
    applyTrayMenuStyle();

    // ---- 共享服务（组合根持有所有权，注入各功能模块） ----
    m_ocr = new RapidOcrService(this);
    m_services = new AppServices(this);
    m_services->hotkey = &m_hotKey;
    m_services->ocr = m_ocr;
    // 桌面表面：注入通道 + 共享画布 + 面板事件路由（日历/收纳盒等贴壁纸
    // 面板共用；本体只有隐藏 1x1 窗，重活在 startDuty，由模块延迟触发）
    m_desktopSurface = new DesktopSurfaceHost();
    m_services->desktopSurface = m_desktopSurface;
    // 托盘气泡通知（模块的非交互结果反馈，如贴图 OCR 完成/失败）
    m_services->notify = [this](const QString &title, const QString &body) {
        m_tray->showMessage(title, body, QSystemTrayIcon::Information);
    };
    // 日历模块托盘「日历设置」入口：打开应用设置对话框并定位桌面日历页
    m_services->openCalendarSettings = [this] { onShowSettings(true); };

    // 设置保存广播 → 托盘菜单样式随方向重取（setFluentPaletteDirection 已在
    // SettingsDialog 保存路径先行更新，此处只重读）
    connect(m_services, &AppServices::settingsChanged, this,
            [this] { m_menu->setStyleSheet(fluentMenuQss(fluentTheme(uiColorSchemeDark()))); });

    // 401 登录失效强制重登弹窗（批 A2，协议 v1.2）：SyncModule 三路请求感知
    // 401 后触发。模态单按钮弹窗（文案与状态行同源 syncAuthLostMessage），
    // 确认后接登录弹窗引导重登。父窗 nullptr：本类是 QObject 非窗体托不住
    // QWidget（同 T-122 裁决对话框先例），独立顶层窗置顶，设置页开着不被遮挡。
    // 防重入双保险：SyncModule 侧 m_authLostPrompted 只触发一次，本侧
    // m_authLostPromptShown 挡 exec 嵌套事件循环期间的再触发
    m_services->syncAuthLostPrompt = [this] {
        if (m_authLostPromptShown)
            return;
        m_authLostPromptShown = true;
        QMessageBox box(nullptr);
        box.setWindowTitle(QStringLiteral("GoodyBox 同步"));
        box.setText(syncAuthLostMessage());
        box.setStandardButtons(QMessageBox::Ok);
        box.setButtonText(QMessageBox::Ok, QStringLiteral("重新登录"));
        box.exec(); // 单按钮：任何关闭路径都返回 Ok，关闭即视为确认重登
        m_authLostPromptShown = false;
        // 复用设置页同款账号弹窗流（预填用户名/服务器地址；登录窗带「去注册」
        // 链位——401 重登链路同等覆盖无账号场景）。登录或注册成功后广播
        // settingsChanged（对齐设置页 afterAuth 链），模块起跑与状态行刷新
        if (m_services && runSyncAccountFlow(m_services, nullptr))
            m_services->notifySettingsChanged();
    };

    // agent 死信角标（T-108 M2/D3）：n>0 在托盘底图右上角合成红点+计数，
    // tooltip 提示；n=0 还原底图。角标 QIcon 合成仅状态翻转时执行一次
    //（最简两态版：有点/无点，蓝图 §7.5 回退方案=仅气泡）
    m_services->agentSetDeadLetterBadge = [this](int n) {
        if (n == m_agentDeadCount)
            return;
        m_agentDeadCount = n;
        if (n <= 0) {
            m_tray->setIcon(QIcon(QStringLiteral(":/app_icon.svg")));
            m_tray->setToolTip("GoodyBox\n按 F1 截图");
            return;
        }
        QPixmap base = QIcon(QStringLiteral(":/app_icon.svg")).pixmap(64, 64);
        QPainter painter(&base);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0xd9, 0x3b, 0x3b));
        painter.drawEllipse(QRect(38, 38, 24, 24));
        painter.setPen(QColor(Qt::white));
        painter.drawText(QRect(38, 38, 24, 24), Qt::AlignCenter,
                         n > 9 ? QStringLiteral("9+") : QString::number(n));
        painter.end();
        m_tray->setIcon(QIcon(base));
        m_tray->setToolTip(QStringLiteral("GoodyBox\n%1 条管家投递失败（死信）").arg(n));
    };

    // ---- 注册功能模块（注册顺序 = 托盘菜单中功能项顺序；拔插功能改此处） ----
    m_registry.add(std::make_unique<CaptureModule>());
    m_registry.add(std::make_unique<PinModule>());
    m_registry.add(std::make_unique<SelectionTranslateModule>());
    m_registry.add(std::make_unique<ActivityMonitorModule>());
    m_registry.add(std::make_unique<GahModule>()); // T-108 GAH 智能体宿主（拉起/保活自研侧车）
    m_registry.add(std::make_unique<AgentInboxModule>()); // T-108 M2 收件表（手动卡/排空/死信）
    m_registry.add(std::make_unique<AgentOutboxModule>()); // T-108 M2 发件箱（outbox watcher/节流）
    m_registry.add(std::make_unique<CalendarModule>());
    m_registry.add(std::make_unique<BoxModule>());
    m_registry.add(std::make_unique<SearchModule>()); // T-093 全盘文件秒搜
    m_registry.add(std::make_unique<SyncModule>()); // T-130 待办云同步（默认关，关=行为不变）
    m_registry.initAll(*m_services);

    // ---- 跨进程生效协议（T-074 M2.5）：goodybox_mcp_server（dsh 拉起的独立
    // 进程）代表 agent 改写数据文件后 touch dirty 标记，此处统一收口——
    // settings → sync + 广播；calendar → 宿主重载；box → 广播（重应用）----
    const QString dataRoot = Paths::dataRoot();
    auto *syncWatcher = new ExternalSyncWatcher(dataRoot, this);
    connect(syncWatcher, &ExternalSyncWatcher::settingsDirty, this, [this] {
        Settings::instance().syncExternal();
        m_services->notifySettingsChanged();
    });
    connect(syncWatcher, &ExternalSyncWatcher::calendarDirty, this, [this] {
        if (m_services->calendarApplySettings)
            m_services->calendarApplySettings();
    });
    connect(syncWatcher, &ExternalSyncWatcher::boxDirty, this, [this] {
        Settings::instance().syncExternal();
        m_services->notifySettingsChanged();
    });
    // ---- T-122 AI 待办提案裁决：dirty → 5s 防抖聚合（agent 一轮可连发多提案）
    // → 裁决对话框常驻单例热刷新；关闭后 10 分钟冷却，到期仍有未裁决提案则
    // 补弹一次（批4：原实现冷却结束后无任何再现触发） ----
    if (!m_todoProposalDebounce) {
        m_todoProposalDebounce = new QTimer(this);
        m_todoProposalDebounce->setSingleShot(true);
        m_todoProposalDebounce->setInterval(5000);
        connect(m_todoProposalDebounce, &QTimer::timeout, this, [this] {
            const QString root = Paths::dataRoot();
            const QDir propDir(root + QStringLiteral("/todo-proposals"));
            if (m_todoProposalCooldown.isValid()
                && m_todoProposalCooldown.elapsed() < 10 * 60 * 1000)
                return; // 冷却期：用户刚关过弹窗，不重复打扰（提案保留待下次）
            if (readTodoProposals(propDir.absolutePath()).isEmpty())
                return; // 全部已裁决/过期：静默清场
            m_todoProposalCooldown.start();
            // parent=nullptr：MainWindow 是 QObject 非窗体，托不住 QWidget——
            // 裁决对话框作为独立顶层窗（非模态，关后冷却不重复打扰）
            m_todoProposalDialog = new TodoProposalDialog(
                root, propDir.absolutePath(),
                [this](const QString &feedback) {
                    if (m_services)
                        m_services->submitAgentEvent(QStringLiteral("answer"), feedback);
                });
            connect(m_todoProposalDialog, &TodoProposalDialog::destroyed, this,
                    [this] {
                        m_todoProposalDialog = nullptr;
                        m_todoProposalCooldown.restart(); // 关闭即冷却
                        m_todoProposalCooldownTimer->start(); // 到期查一轮补弹（批4）
                    });
            m_todoProposalDialog->show();
        });
    }
    if (!m_todoProposalCooldownTimer) {
        m_todoProposalCooldownTimer = new QTimer(this);
        m_todoProposalCooldownTimer->setSingleShot(true);
        m_todoProposalCooldownTimer->setInterval(10 * 60 * 1000);
        connect(m_todoProposalCooldownTimer, &QTimer::timeout, this, [this] {
            // 冷却到期补弹（批4，兑现 TodoProposalDialog::closeEvent「再现」
            // 注释承诺）：仍有未裁决提案 → 经既有 debounce 路径补弹一次（其
            // 回调自带冷却过期/提案非空判定，单飞不重复弹）；无则安静
            if (m_todoProposalDialog)
                return; // 单飞护栏：弹窗已在则不打扰
            if (readTodoProposals(Paths::dataRoot()
                                  + QStringLiteral("/todo-proposals"))
                    .isEmpty())
                return; // 全部已裁决/过期：安静
            m_todoProposalDebounce->start();
        });
    }
    connect(syncWatcher, &ExternalSyncWatcher::todoProposalsDirty, this, [this] {
        if (m_todoProposalDialog)
            m_todoProposalDialog->refresh(); // 已开窗：新提案热刷新
        else
            m_todoProposalDebounce->start();
    });

    // 截图历史层后台服务（T-074：标注 + 30 天清理；OCR 走共享服务子进程）
    m_captureHistory = new CaptureHistoryJob(dataRoot, m_ocr, this);

    // 能力槽完整性自检：拔掉 CaptureModule 时贴图会静默退化为"剪贴板 + 鼠标位置"，
    // 显式告警避免静默降级（模块间依赖在注册顺序上隐式成立，此处是唯一护栏）
    if (!m_services->captureIntercept)
        qWarning("CaptureModule 未提供 captureIntercept 能力槽，贴图定位退化为剪贴板模式");

    // ---- 外壳自有菜单项（T-069b 起托盘仅设置/关于/退出，模块不再贡献菜单项） ----
    m_menu->addSeparator();
    m_menu->addAction("设置...", this, &MainWindow::onShowSettings);
    m_menu->addSeparator();
    m_menu->addAction("关于", [this] {
        QMessageBox box(nullptr);
        box.setWindowTitle(QStringLiteral("关于 GoodyBox"));
        // 构建时间用于辨别安装的是哪一版包（多轮修复期间包名相同易混淆）
        box.setText(QStringLiteral("GoodyBox v" GOODYBOX_VERSION "\n\n"
                                   "Windows 全局实用小工具箱：区域截图 + OCR + 划词翻译 + 贴图\n"
                                   "+ 活动监控 + 桌面日历/待办 + 收纳盒 + 全盘秒搜 + GAH 智能体管家\n\n"
                                   "快捷键：F1 截图 · F3 贴图 · Ctrl+T 划词翻译 · Ctrl+G 智能体网页 · Ctrl+Q 全盘秒搜\n"
                                   "OCR 引擎：RapidOCR（本地离线）\n"
                                   "翻译：OpenAI 兼容 / Anthropic 双协议大模型 API（可配置）\n\n"
                                   "构建时间：%1 %2")
                        .arg(QLatin1String(__DATE__), QLatin1String(__TIME__)));
        // 标准按钮 + setButtonText（绕开 QAbstractButton* 判定，exec 返回值判定）
        box.setStandardButtons(QMessageBox::Ok | QMessageBox::Yes);
        box.setButtonText(QMessageBox::Yes, QStringLiteral("检查更新"));
        if (box.exec() == QMessageBox::Yes)
            doUpdateCheck(true);
    });
    m_menu->addSeparator();
    m_menu->addAction("退出", this, &QApplication::quit);

    m_tray->setContextMenu(m_menu);
    m_tray->show();

    // T-069b F1 卡顿取证：托盘菜单弹出/关闭打链路标记（探针 mark 全量落盘，
    // 与 F1 链路分段标记按 QPC 对时——定位"菜单拉起时 F1 卡顿"的竞争关系）
    connect(m_menu, &QMenu::aboutToShow, this, [] {
        if (auto *p = MainThreadProbe::instance())
            p->mark("tray_menu_show");
    });
    connect(m_menu, &QMenu::aboutToHide, this, [] {
        if (auto *p = MainThreadProbe::instance())
            p->mark("tray_menu_hide");
    });

    // 热键注册失败的统一告知（模块 init 时记录；气泡须在托盘可见后弹出）。
    // 失败名已带具体原因（"F1：已被其他程序占用"/Win32 错误码），此处不再复述。
    // 聚合为一条气泡：Windows 托盘气泡同一时刻只显示一条，逐条弹后发覆盖
    // 先发，失败 2 个以上时用户只能看到最后一条（T-062）
    const QStringList failedHotKeys = m_services->takeFailedHotKeyNames();
    if (!failedHotKeys.isEmpty()) {
        m_tray->showMessage(QStringLiteral("热键注册失败"),
            QStringLiteral("%1\n对应快捷键暂不可用，仍可通过托盘菜单使用相应功能。")
                .arg(failedHotKeys.join(QLatin1Char('\n'))),
            QSystemTrayIcon::Warning);
    }

    // 启动更新自查：延迟 5s（避开启动路径，红线 6），静默模式——仅发现新版时
    // 弹提示，无更新/失败不打扰；用户"跳过此版本"后同版本不再提示
    QTimer::singleShot(5000, this, [this] { doUpdateCheck(false); });
    // T-077：24h 定期重查（常驻形态下运行数天也能跟上发布节奏）
    m_updateTimer = new QTimer(this);
    m_updateTimer->setInterval(24 * 60 * 60 * 1000);
    connect(m_updateTimer, &QTimer::timeout, this, [this] { doUpdateCheck(false); });
    m_updateTimer->start();
}

void MainWindow::doUpdateCheck(bool interactive)
{
    auto *checker = new UpdateChecker(this);
    connect(checker, &UpdateChecker::updateAvailable, this,
            [this, interactive](const QString &version, const QString &url,
                                const QString &installerUrl) {
                // 启动静默模式：用户跳过过的版本不再提示（手动检查不受限）
                if (!interactive && version == Settings::instance().updateIgnoredVersion())
                    return;
                // T-077 自动更新门控：安装器直链 + 安装器形态 → 可静默装；
                // 开发树（无 unins000.exe）保持跳转下载页（防覆盖源码树产物）
                const bool autoInstall = !installerUrl.isEmpty()
                                         && UpdateDownloader::canAutoInstall();
                QMessageBox box(nullptr);
                box.setWindowTitle(QStringLiteral("发现新版本"));
                box.setText(QStringLiteral("GoodyBox %1 已发布（当前版本 v%2）。\n\n%3")
                                .arg(version, QLatin1String(GOODYBOX_VERSION),
                                     autoInstall
                                         ? QStringLiteral("下载安装包后将自动静默安装并重启 GoodyBox。")
                                         : QStringLiteral("是否前往下载页获取安装包？")));
                // 标准按钮 + setButtonText（exec 返回值判定，绕开 QAbstractButton*）
                box.setStandardButtons(QMessageBox::Yes | QMessageBox::No
                                       | QMessageBox::Cancel);
                box.setButtonText(QMessageBox::Yes,
                                  autoInstall ? QStringLiteral("立即更新")
                                              : QStringLiteral("前往下载"));
                box.setButtonText(QMessageBox::No, QStringLiteral("跳过此版本"));
                box.setButtonText(QMessageBox::Cancel, QStringLiteral("关闭"));
                const int pick = box.exec();
                if (pick == QMessageBox::Yes) {
                    if (!autoInstall) {
                        QDesktopServices::openUrl(QUrl(url));
                        return;
                    }
                    auto *progress = new QProgressDialog(
                        QStringLiteral("正在下载更新包…"), QStringLiteral("取消"), 0, 100,
                        nullptr);
                    progress->setWindowTitle(QStringLiteral("GoodyBox 更新"));
                    progress->setWindowModality(Qt::NonModal);
                    // downloader 挂到进度框下随其回收（R3-1 X4）：原
                    // box.parentWidget() 实为 nullptr（QMessageBox 无父构造），
                    // downloader 连同内部网络对象悬空到进程退出。失败与启动
                    // 安装两条路径都在下载任务终结后才 deleteLater 进度框，
                    // 父亡连带回收，无中断在途下载的分支；取消钮只隐藏进度框
                    // 不销毁，在途下载照常完成后再回收
                    auto *downloader = new UpdateDownloader(progress);
                    progress->show();
                    connect(downloader, &UpdateDownloader::downloadProgress,
                            progress, [progress](qint64 got, qint64 total) {
                                if (total > 0)
                                    progress->setValue(int(got * 100 / total));
                            });
                    connect(downloader, &UpdateDownloader::failed, progress,
                            [progress](const QString &reason) {
                                progress->close();
                                progress->deleteLater();
                                QMessageBox::warning(nullptr,
                                                     QStringLiteral("自动更新失败"), reason);
                            });
                    connect(downloader, &UpdateDownloader::installerLaunched,
                            progress, [progress](const QString &) {
                                progress->close();
                                progress->deleteLater();
                                // 安装器已等锁接管：主程序退出（/RESTARTAPPLICATIONS
                                // 会自动重启新版）
                                QCoreApplication::exit(0);
                            });
                    downloader->downloadAndInstall(installerUrl);
                } else if (pick == QMessageBox::No && interactive) {
                    Settings::instance().setUpdateIgnoredVersion(version);
                }
            });
    connect(checker, &UpdateChecker::upToDate, this, [interactive] {
        if (interactive)
            QMessageBox::information(nullptr, QStringLiteral("检查更新"),
                                     QStringLiteral("当前已是最新版本。"));
    });
    connect(checker, &UpdateChecker::checkFailed, this, [interactive](const QString &reason) {
        if (interactive)
            QMessageBox::warning(nullptr, QStringLiteral("检查更新失败"), reason);
    });
    checker->checkForUpdates(interactive);
}

MainWindow::~MainWindow()
{
    qInfo("MainWindow: 退出反装配开始（shutdownAll→停值守）");
    // 退出前反装配：模块在其 shutdown 中撤销发布到 AppServices 的能力槽，
    // 避免槽位/热键回调在成员析构窗口内访问悬垂的模块 this
    m_registry.shutdownAll();
    // T-062 修复: m_desktopSurface 无 parent、无他人 delete，原先析构体永不
    // 执行 → 退出路径注入解除（stopDuty→StopDock）断链，explorer 内注入 DLL
    // 与共享画布跨进程残留。此处确定性析构（quit 流程：托盘「退出」→
    // app.exec() 返回 → 本析构体，此时 QApplication 仍在，删 QWidget 安全）。
    // 顺序关键：先 shutdownAll 让模块 unregisterPanel，再停值守——恰为
    // stopDuty/析构体内部顺序；无双重释放（所有权唯一在本类）
    delete m_desktopSurface;
    m_desktopSurface = nullptr;
    if (m_services)
        m_services->desktopSurface = nullptr; // 消除悬垂槽位指针
    delete m_menu; // 托盘菜单无 QWidget 父对象，显式释放（action 随之销毁）
    m_menu = nullptr;
}

// 模态打开设置对话框；openCalendarPage 为 true 时定位桌面日历页
//（Goody 日历托盘入口复用）。2026-11-19 Fluent 改版（M1）：设置即时生效——
// 对话框内每次变更已自行写 Settings 并经 notifySettingsChanged 广播，
// 这里不再有 Accepted 后统一广播（关闭/Esc 路径同样已生效，防抖冲刷由
// SettingsDialog::done 负责）
void MainWindow::onShowSettings(bool openCalendarPage)
{
    // T-119 非模态化：exec() 的应用级模态会挡住全部应用级窗口（收纳盒管理等
    // 无法点击）与截图 overlay（F1 打开即卡顿直到 Esc），用户实报两案。改
    // 常驻单例：已开则只前置/激活（openCalendarPage 仍生效定位日历页）；
    // WA_DeleteOnClose 随关随删，防抖冲刷仍走 SettingsDialog::done（关闭/
    // Esc 路径同样已生效）
    if (m_settingsDlg) {
        m_settingsDlg->raise();
        m_settingsDlg->activateWindow();
        if (openCalendarPage)
            m_settingsDlg->openCalendarPage();
        return;
    }
    m_settingsDlg = new SettingsDialog(m_services);
    m_settingsDlg->setAttribute(Qt::WA_DeleteOnClose);
    connect(m_settingsDlg, &QObject::destroyed, this, [this] { m_settingsDlg = nullptr; });
    if (openCalendarPage)
        m_settingsDlg->openCalendarPage();
    // T-062 修复: 无 parent 模态对话框落屏由系统默认决定，多屏不可控
    //（P-059 家族：无主 QDialog 曾落副屏）——按主屏可用区居中（对齐
    // GoodyWindow 几何先例）。adjustSize 先定尺寸（与 show 时未显式 resize
    // 的 adjustedSize 同源），再按该尺寸居中
    m_settingsDlg->adjustSize();
    const QRect avail = QGuiApplication::primaryScreen()->availableGeometry();
    m_settingsDlg->move(avail.center() - m_settingsDlg->rect().center());
    m_settingsDlg->show();
    m_settingsDlg->raise();
    m_settingsDlg->activateWindow();
}

} // namespace goodybox
