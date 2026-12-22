#include "SyncTypes.h"

#include <QJsonObject>
#include <QJsonValue>

namespace goodybox {

QJsonObject SyncItem::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("uuid"), uuid);
    o.insert(QStringLiteral("type"), QStringLiteral("todo"));
    o.insert(QStringLiteral("date"), date.isValid() ? date.toString(QStringLiteral("yyyy-MM-dd"))
                                                    : QString());
    o.insert(QStringLiteral("text"), text);
    o.insert(QStringLiteral("title"), title);
    o.insert(QStringLiteral("desc"), desc);
    o.insert(QStringLiteral("done"), done);
    o.insert(QStringLiteral("time"), time);
    o.insert(QStringLiteral("remindMinutes"), remindMinutes);
    if (!cipher.isEmpty())
        o.insert(QStringLiteral("cipher"), cipher);
    o.insert(QStringLiteral("deleted"), deleted);
    o.insert(QStringLiteral("updated_at"), double(updatedAt));
    return o;
}

SyncItem SyncItem::fromJson(const QJsonObject &o)
{
    SyncItem it;
    it.uuid = o.value(QStringLiteral("uuid")).toString();
    it.date = QDate::fromString(o.value(QStringLiteral("date")).toString(),
                                QStringLiteral("yyyy-MM-dd"));
    it.text = o.value(QStringLiteral("text")).toString();
    it.title = o.value(QStringLiteral("title")).toString();
    it.desc = o.value(QStringLiteral("desc")).toString();
    it.done = o.value(QStringLiteral("done")).toBool(false);
    it.time = o.value(QStringLiteral("time")).toString();
    it.remindMinutes = o.value(QStringLiteral("remindMinutes")).toInt(-1);
    it.cipher = o.value(QStringLiteral("cipher")).toString();
    it.deleted = o.value(QStringLiteral("deleted")).toBool(false);
    it.updatedAt = qint64(o.value(QStringLiteral("updated_at")).toDouble(0));
    return it;
}

CalendarTaskItem syncItemToCalendar(const SyncItem &item)
{
    CalendarTaskItem t;
    t.text = item.text;
    t.done = item.done;
    t.time = item.time;
    t.id = item.uuid;
    t.remindMinutes = item.remindMinutes;
    t.title = item.title;
    t.description = item.desc;
    // t.notified / t.ai 保持默认 false（本地态不来自协议；原位更新路径由
    // 调用方保留现值，见 SyncEngine 注释）
    return t;
}

SyncItem calendarToSyncItem(const QDate &date, const CalendarTaskItem &t)
{
    SyncItem it;
    it.uuid = t.id;
    it.date = date;
    it.text = t.text;
    it.title = t.title;
    it.desc = t.description;
    it.done = t.done;
    it.time = t.time;
    it.remindMinutes = t.remindMinutes;
    it.deleted = false;
    return it;
}

QVector<SyncEntry> filterVisible(const QVector<SyncEntry> &entries)
{
    QVector<SyncEntry> out;
    out.reserve(entries.size());
    for (const SyncEntry &e : entries)
        if (isVisibleItem(e.item))
            out.append(e);
    return out;
}

} // namespace goodybox
