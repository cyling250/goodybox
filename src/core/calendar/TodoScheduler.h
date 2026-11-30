#pragma once

#include <QDateTime>
#include <QVector>

#include "core/calendar/CalendarTaskStore.h"

namespace poptools {

// 一条到期代办（TodoScheduler 扫描结果；标记 notified 由调用方按下标回写）
struct TodoDue
{
    QDate date;
    int index = -1;        // 当日列表中的下标（回写 store 用）
    QString id;            // 条目 id（扫面板侧懒派发后恒非空）
    QString text;
    QTime time;
    int remindMinutes = 0; // 实际生效的提前量（已折叠全局默认，>0）
    QDateTime remindAt;    // 提醒时刻 = 代办时刻 - 提前量
};

// ============================================================
// 代办提醒调度决策（T-088）：纯函数、零副作用、零磁盘访问——store 由调用方
// 注入（可 fromJson 构造单测样本），「标记已提醒」的落盘也归调用方。
// 规则（2026-11-30 需求单代决 1/4/7）：
//   * 只提醒带 HH:mm 的代办；无时间 = 全天代办，永不提醒
//   * 提前量折叠：条目 remindMinutes -1=跟随全局默认；0=不提醒；1..720 覆盖
//   * 到期 = now >= remindAt 且 now - remindAt <= 宽限窗（错过补弹；宽限外
//     的陈年过期条目静默跳过，跨日堆弹窗的事不干）
//   * done 或 notified 的条目跳过
// ============================================================
class TodoScheduler
{
public:
    static constexpr int kMaxLeadMinutes = 720;    // 提前量上限（12h）
    static constexpr qint64 kOverdueGraceSec = 12 * 3600; // 错过补弹宽限（12h）

    // 有效提前量折叠（-1=跟随全局；负值非法按 -1；>上限按上限钳）
    static int effectiveLead(const CalendarTaskItem &item, int globalDefaultMinutes);

    // 扫描「现在应提醒」的代办清单。不改 store：需要标记 notified / 懒派发 id
    // 的条目在返回值里带 (date, index)，调用方回写（见 CalendarPanel::takeDueTodos）
    static QVector<TodoDue> dueTodos(const CalendarTaskStore &store,
                                     const QDateTime &now, int globalDefaultMinutes);
};

} // namespace poptools
