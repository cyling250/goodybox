#include "TodoScheduler.h"

#include <QTime>

namespace goodybox {

int TodoScheduler::effectiveLead(const CalendarTaskItem &item, int globalDefaultMinutes)
{
    int lead = item.remindMinutes;
    if (lead < 0)
        lead = globalDefaultMinutes; // -1（及误写的其他负值）= 跟随全局
    if (lead <= 0)
        return 0; // 0 = 显式不提醒（含全局关闸）
    return qMin(lead, kMaxLeadMinutes);
}

QVector<TodoDue> TodoScheduler::dueTodos(const CalendarTaskStore &store,
                                         const QDateTime &now, int globalDefaultMinutes)
{
    QVector<TodoDue> out;
    // all() 的键集拷贝再遍历：调用方回写 set() 会增删哈希键，禁止迭代中变更
    const QList<QString> keys = store.all().keys();
    for (const QString &key : keys) {
        const QDate date = QDate::fromString(key, QStringLiteral("yyyy-MM-dd"));
        if (!date.isValid())
            continue;
        const QVector<CalendarTaskItem> items = store.get(date);
        for (int i = 0; i < items.size(); ++i) {
            const CalendarTaskItem &item = items.at(i);
            if (!isVisibleItem(item))
                continue; // T-122：AI 待办用户不可见，不弹提醒（单一出口，批4）
            if (item.done || item.notified || item.time.isEmpty())
                continue;
            const QTime t = QTime::fromString(item.time, QStringLiteral("HH:mm"));
            if (!t.isValid())
                continue; // 时间串损坏：静默跳过（提醒宁缺勿滥）
            const int lead = effectiveLead(item, globalDefaultMinutes);
            if (lead <= 0)
                continue;
            const QDateTime remindAt(date, t);
            const QDateTime at = remindAt.addSecs(-qint64(lead) * 60);
            if (now < at)
                continue; // 未到提醒时刻
            if (at.secsTo(now) > kOverdueGraceSec)
                continue; // 宽限外的陈年过期：不补弹
            TodoDue due;
            due.date = date;
            due.index = i;
            due.id = item.id;
            due.text = item.text;
            due.time = t;
            due.remindMinutes = lead;
            due.remindAt = at;
            out.append(due);
        }
    }
    return out;
}

TodoVisualState todoVisualState(const CalendarTaskItem &item, const QDate &date,
                                const QDate &today, const QTime &now)
{
    if (item.done)
        return TodoVisualState::Done; // 完成态优先（含往日：往日已完成=绿）
    if (date < today)
        return TodoVisualState::Overdue; // 往日未完成
    if (date == today) {
        const QTime t = QTime::fromString(item.time, QStringLiteral("HH:mm"));
        if (t.isValid() && t < now)
            return TodoVisualState::Overdue; // 今天带时间已过点未完成
    }
    return TodoVisualState::Waiting; // 未来 / 今天无时间 / 今天未到时
}

} // namespace goodybox
