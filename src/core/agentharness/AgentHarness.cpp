#include "AgentHarness.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

namespace goodybox {
namespace agentharness {

namespace {
QString statusOf(const QJsonObject &o)
{
    const QString s = o[QStringLiteral("status")].toString();
    return s.isEmpty() ? QStringLiteral("pending") : s;
}
} // namespace

InboxDocument InboxDocument::fromJson(const QByteArray &raw)
{
    InboxDocument doc;
    const QJsonObject root = QJsonDocument::fromJson(raw).object();
    if (root.isEmpty())
        return doc; // 坏档/空档：空版（调用方已有数据时不回写覆盖）
    doc.version = root.value(QStringLiteral("version")).toInt(1);
    const QJsonArray events = root.value(QStringLiteral("events")).toArray();
    for (qsizetype i = 0; i < events.size(); ++i) {
        const QJsonObject o = events.at(i).toObject();
        AgentEvent e;
        e.id = o.value(QStringLiteral("id")).toString();
        if (e.id.isEmpty())
            continue; // 无 id 的残条丢弃
        e.source = o.value(QStringLiteral("source")).toString();
        e.text = o.value(QStringLiteral("text")).toString();
        e.createdAtMs = static_cast<qint64>(o.value(QStringLiteral("createdAtMs")).toDouble(0));
        e.status = statusOf(o);
        e.tries = o.value(QStringLiteral("tries")).toInt(0);
        e.nextAttemptMs =
            static_cast<qint64>(o.value(QStringLiteral("nextAttemptMs")).toDouble(0));
        e.lastError = o.value(QStringLiteral("lastError")).toString();
        doc.events.append(e);
    }
    const QJsonObject bookmarks = root.value(QStringLiteral("bookmarks")).toObject();
    for (auto it = bookmarks.constBegin(); it != bookmarks.constEnd(); ++it)
        doc.bookmarks.insert(it.key(), static_cast<qint64>(it.value().toDouble(0)));
    return doc;
}

QByteArray InboxDocument::toJson() const
{
    QJsonArray eventsJson;
    for (const AgentEvent &e : this->events) {
        QJsonObject o;
        o[QStringLiteral("id")] = e.id;
        o[QStringLiteral("source")] = e.source;
        o[QStringLiteral("text")] = e.text;
        o[QStringLiteral("createdAtMs")] = double(e.createdAtMs);
        o[QStringLiteral("status")] = e.status;
        o[QStringLiteral("tries")] = e.tries;
        o[QStringLiteral("nextAttemptMs")] = double(e.nextAttemptMs);
        if (!e.lastError.isEmpty())
            o[QStringLiteral("lastError")] = e.lastError;
        eventsJson.append(o);
    }
    QJsonObject bookmarksJson;
    for (auto it = bookmarks.constBegin(); it != bookmarks.constEnd(); ++it)
        bookmarksJson[it.key()] = double(it.value());
    QJsonObject root;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("events")] = eventsJson;
    root[QStringLiteral("bookmarks")] = bookmarksJson;
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

qint64 nextBackoffMs(int tries)
{
    switch (tries) {
    case 1: return 60'000; // 第 1 次失败 → 1 分钟
    case 2: return 5 * 60'000; // 第 2 次 → 5 分钟
    default: return 15 * 60'000; // 第 3 次（已死，保留值供参考）
    }
}

bool isDead(int tries)
{
    return tries >= 3;
}

bool inQuietHours(int hour, const OutboxPolicyConfig &cfg)
{
    if (cfg.quietStartHour < 0 || cfg.quietEndHour < 0)
        return false;
    if (cfg.quietStartHour <= cfg.quietEndHour)
        return hour >= cfg.quietStartHour && hour < cfg.quietEndHour;
    return hour >= cfg.quietStartHour || hour < cfg.quietEndHour; // 跨午夜（22→8）
}

bool notifyAllowed(int hour, int sentToday, const OutboxPolicyConfig &cfg)
{
    return !inQuietHours(hour, cfg) && sentToday < cfg.dailyLimit;
}

QByteArray wakeRequestBody(const QString &source, const QString &text, const QString &dedupKey)
{
    QJsonObject body;
    body[QStringLiteral("source")] = source;
    body[QStringLiteral("text")] = text;
    // 幂等键（T-108 M3 追加）：收件事件 id 贯穿投递链，GAH 端按它去重——
    // 重复投递（drain 在途重拍/重启重投）不再引发重复 run（月报 4 连跑实锤）
    if (!dedupKey.isEmpty())
        body[QStringLiteral("dedupKey")] = dedupKey;
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

ScheduledTaskDue dueScheduledTasks(qint64 nowMs,
                                   const QHash<QString, qint64> &lastFired,
                                   bool todoEnabled,
                                   const ScheduleIntervals &iv)
{
    ScheduledTaskDue due;
    const QDateTime now = QDateTime::fromMSecsSinceEpoch(nowMs);
    const auto hoursSince = [&nowMs, &lastFired](const QString &kind) -> double {
        const auto it = lastFired.constFind(kind);
        if (it == lastFired.constEnd())
            return 1e9; // 从未跑过（首启补跑）
        return static_cast<double>(nowMs - it.value()) / 3600'000.0;
    };
    due.digest = hoursSince(QStringLiteral("digest")) >= iv.digestIntervalHours;
    due.todo = todoEnabled &&
               hoursSince(QStringLiteral("todo")) >= iv.todoIntervalHours;
    // 月报：本日未跑且到点（monthlyHour 闸）
    const auto it = lastFired.constFind(QStringLiteral("monthly"));
    const bool ranToday =
        it != lastFired.constEnd() &&
        QDateTime::fromMSecsSinceEpoch(it.value()).date() == now.date();
    due.monthly = !ranToday && now.time().hour() >= iv.monthlyHour;
    return due;
}

} // namespace agentharness
} // namespace goodybox
