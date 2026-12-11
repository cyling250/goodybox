// ============================================================
// TodoProposal 实现（语义见 .h）。T-138 直写制：本文件只剩 applyTodoProposal
// ——改类操作的单一语义源；原提案文件协议（toJson/fromJson/写读过期删除）
// 已随裁决弹窗链退役。
// ============================================================

#include "TodoProposal.h"

#include "TodoScheduler.h" // kMaxLeadMinutes（提前量上限，两处同口径）

#include <algorithm>

namespace goodybox {

bool applyTodoProposal(CalendarTaskStore &store, const TodoProposal &p,
                       QString *note)
{
    if (!p.date.isValid()) {
        if (note)
            *note = QStringLiteral("日期非法");
        return false;
    }
    QVector<CalendarTaskItem> items = store.get(p.date);

    if (p.action == QLatin1String("add")) {
        CalendarTaskItem item;
        item.text = p.title.isEmpty() ? p.text : p.title;
        item.title = p.title.isEmpty() ? p.text : p.title;
        item.description = p.desc;
        item.time = p.time;
        item.id = p.id.isEmpty() ? CalendarTaskItem::makeId() : p.id; // 调用方预生成则沿用（payload 回填同 id）
        // T-138：直写制不再打 ai 标记——AI 写的待办=用户可见待办（ai 滤网
        // 代码保留服务旧档 ai=true 条目）
        // 提前量钳制与 McpToolsDomain::clampRemindMinutes 同口径（负值=跟随全局）
        item.remindMinutes =
            p.remindMinutes < 0 ? -1 : qMin(p.remindMinutes, int(TodoScheduler::kMaxLeadMinutes));
        items.append(item);
        store.set(p.date, items);
        if (note)
            *note = QStringLiteral("已新增待办「%1」").arg(item.displayTitle());
        return true;
    }

    // 定位走 CalendarTaskStore.h 的 locateTodo 单一实现（批4：与 McpToolsDomain
    // 的 findTodoIndex 同构收口，防两处口径漂移）
    const int at = locateTodo(items, p.targetId, p.targetMatch);
    if (at < 0) {
        if (note)
            *note = QStringLiteral("该日期已无匹配的待办（可能已被用户改动）");
        return false;
    }

    if (p.action == QLatin1String("complete")) {
        items[at].done = p.done;
        store.set(p.date, items);
        if (note)
            *note = p.done ? QStringLiteral("已标记完成「%1」").arg(items.at(at).displayTitle())
                           : QStringLiteral("已重新打开「%1」").arg(items.at(at).displayTitle());
        return true;
    }
    if (p.action == QLatin1String("delete")) {
        const QString removed = items.at(at).displayTitle();
        items.remove(at);
        store.set(p.date, items);
        if (note)
            *note = QStringLiteral("已删除「%1」").arg(removed);
        return true;
    }
    if (p.action == QLatin1String("edit")) {
        bool remindChanged = false;
        if (p.hasTitle && !p.newTitle.isEmpty()) {
            items[at].title = p.newTitle;
            items[at].text = p.newTitle;
        }
        if (p.hasDesc)
            items[at].description = p.newDesc;
        if (p.hasTime) {
            remindChanged = remindChanged || items[at].time != p.newTime;
            items[at].time = p.newTime;
        }
        if (p.hasRemind) {
            remindChanged = remindChanged || items[at].remindMinutes != p.newRemind;
            items[at].remindMinutes = p.newRemind;
        }
        if (remindChanged || p.hasResetReminder)
            items[at].notified = false; // 提醒参数变了：允许按新参数再提醒
        // T-138：跨日改期——字段改完后从源日期移除、按原 id 落到目标日期
        //（两次 set，各自即时落盘；时间线上的面板重载由 calendar.dirty 统一唤醒）
        if (p.hasNewDate && p.newDate.isValid() && p.newDate != p.date) {
            CalendarTaskItem moved = items.takeAt(at);
            store.set(p.date, items); // 源日期列表写回（takeAt 只改本地副本，漏了这步=源条目不消失）
            QVector<CalendarTaskItem> target = store.get(p.newDate);
            target.append(moved);
            store.set(p.newDate, target);
            if (note)
                *note = QStringLiteral("已改期并移动「%1」至 %2")
                            .arg(moved.displayTitle(),
                                 p.newDate.toString(QStringLiteral("yyyy-MM-dd")));
            return true;
        }
        store.set(p.date, items);
        if (note)
            *note = QStringLiteral("已修改「%1」").arg(items[at].displayTitle());
        return true;
    }
    if (note)
        *note = QStringLiteral("未知操作类型：%1").arg(p.action);
    return false;
}

} // namespace goodybox
