#pragma once

#include "app/IFeatureModule.h"
#include "core/calendar/CalendarTaskStore.h"
#include "core/calendar/TodoScheduler.h" // TodoDue（提醒队列元素，T-088）

#include <QHash>
#include <QPointer>

class QTimer;
class QWidget;

namespace poptools {

class AppServices;
class CalendarPanel;

// ============================================================
// 桌面日历功能模块：注入式贴壁纸日历（照搬 E:\rlqd 复刻实现）。
// 注入通道与共享画布由组合根的 DesktopSurfaceHost 承载（T-059 起，与收纳盒
// 共用）；本模块只装配日历面板（重活延迟启动）。T-069b 托盘菜单精简：
// 显示/调整/设置/停用托盘入口撤除，等价入口收进设置页桌面日历页
//（calendarAdjust/calendarDutyStopped/calendarSetDuty 槽）。
// T-088（2026-11-30）：双击格子改出代办面板 + 代办提醒控制器——30s 节拍扫
// 到期代办（TodoScheduler 纯逻辑在面板三槽），弹置顶可操作提醒窗（一次一条
// 排队；稍后=运行时 snooze 10 分钟内存表，不改存储）。
// ============================================================
class CalendarModule : public IFeatureModule
{
public:
    QString id() const override { return QStringLiteral("calendar"); }
    void init(AppServices &services) override;
    void shutdown() override;

private:
    // ---- 代办提醒控制器（T-088；QObject 归属面板，模块非 QObject） ----
    void onReminderTick(); // 30s 节拍 + 启动补扫（错过提醒宽限内补弹）
    void showNextAlert();  // 一次一条：上一窗未决则队列等待

    CalendarPanel *m_panel = nullptr;
    int m_panelId = -1;
    AppServices *m_services = nullptr; // shutdown 撤销能力槽用
    QTimer *m_reminderTimer = nullptr; // parent=面板：面板亡则定时器同灭
    QVector<TodoDue> m_alertQueue;
    QHash<QString, qint64> m_snoozeUntilMs; // "yyyy-MM-dd/id" → epoch ms（运行时态）
    QPointer<QWidget> m_activeAlert;        // 当前在飞的提醒窗（未决则不扫不弹）
};

} // namespace poptools
