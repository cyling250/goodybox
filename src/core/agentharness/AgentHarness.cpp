#include "AgentHarness.h"

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>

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
        return doc; // 合法空对象 {}/空数组：空版；坏 JSON 档的留证由 loadInboxDocument 负责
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

// 读 inbox.json + 坏档留证（R5-02）：本库唯一 IO（目录注入，见 .h 注释）。
// 坏档口径与 CalendarTaskStore::fromJson 一致——解析失败或根非 object；
// 合法空对象 {} 与空数组 [] 维持空载现状，不算坏档不产生 .bad
InboxDocument loadInboxDocument(const QString &dir, bool *outBadRenamed)
{
    if (outBadRenamed)
        *outBadRenamed = false;
    InboxDocument doc;
    const QString path = dir + QStringLiteral("/inbox.json");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return doc; // 缺失 = 首次使用：空载不留证
    const QByteArray raw = f.readAll();
    f.close();
    QJsonParseError parseError;
    const QJsonDocument parsed = QJsonDocument::fromJson(raw, &parseError);
    const bool legalEmptyArray = parsed.isArray() && parsed.array().isEmpty();
    if (parseError.error == QJsonParseError::NoError && (parsed.isObject() || legalEmptyArray))
        return InboxDocument::fromJson(raw);
    // 坏档不覆盖式修复：先留证（.bad），再空载继续——此前坏档原地不动，任一
    // enqueue/persistLocked（含 shutdown）都会用空档把它无证覆写掉
    const QString bad = path + QStringLiteral(".bad");
    QFile::remove(bad); // 先删旧证：QFile::rename 目标已存在会失败，只留最近一份
    if (QFile::rename(path, bad) && outBadRenamed)
        *outBadRenamed = true; // 改名失败 = 原档原地保留，下轮 load 再试（不抛）
    return doc;
}

AgentQueueCounts queueCounts(const InboxDocument &inbox, qint64 nowMs)
{
    // 状态行口径（GahModule::queueSummary 委托，批4 O-1 抽纯函数可测）：
    // 在队=pending 总数；排定=pending 且 nextAttemptMs>now（退避未到期）；
    // nextAttemptMs=0 表示立即可试，计入在队不计排定
    AgentQueueCounts out;
    for (const AgentEvent &e : inbox.events) {
        if (e.status != QStringLiteral("pending"))
            continue;
        out.queued++;
        if (e.nextAttemptMs > nowMs)
            out.scheduled++;
    }
    return out;
}

int countReview(const QJsonObject &tasksDocRoot)
{
    // 状态行「待确认」口径（R5-05 收编：GahModule::queueSummary 委托，与
    // queueCounts 同一风格）。容错与原内联遍历逐分支等价：tasks 键缺失或
    // 非数组 → toArray 空计 0；条目非 object → toObject 空对象 status 空
    // 串不计；status 精确等于 "review" 才计；坏 JSON 由调用方解析得空根
    // （QJsonDocument::fromJson 失败档 .object() 即空）同样计 0
    int review = 0;
    const QJsonArray tasks = tasksDocRoot.value(QStringLiteral("tasks")).toArray();
    for (const auto &v : tasks) {
        if (v.toObject()[QStringLiteral("status")].toString() == QStringLiteral("review"))
            review++;
    }
    return review;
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

// ---- CRON 五段（T-116）：解析到布尔集后逐维比对；dom/dow 同受限取或 ----
namespace {

constexpr int kCronLo[5] = {0, 0, 1, 1, 0};
constexpr int kCronHi[5] = {59, 23, 31, 12, 7};
constexpr int kCronFieldCount = 5;

// 单字段展开（逗号分项；每项 * | a | a-b | a-b/n | */n）；非法返回空集
QVector<bool> cronField(const QString &field, int idx)
{
    QVector<bool> set(kCronHi[idx] + 1, false);
    const auto parts = field.split(QLatin1Char(','));
    for (const QString &partRaw : parts) {
        const QString part = partRaw.trimmed();
        if (part.isEmpty())
            return {};
        int lo = kCronLo[idx];
        int hi = kCronHi[idx];
        int step = 1;
        QString range = part;
        const int slash = part.indexOf(QLatin1Char('/'));
        if (slash >= 0) {
            range = part.left(slash);
            step = part.mid(slash + 1).toInt();
            if (step <= 0)
                return {};
        }
        if (range != QLatin1String("*")) {
            static const QRegularExpression numRe(
                QStringLiteral("^(\\d+)(?:-(\\d+))?$"));
            const auto m = numRe.match(range);
            if (!m.hasMatch())
                return {};
            lo = m.captured(1).toInt();
            hi = m.hasCaptured(2) ? m.captured(2).toInt() : lo;
            if (lo < kCronLo[idx] || hi > kCronHi[idx] || lo > hi)
                return {};
        }
        for (int v = lo; v <= hi; v += step) {
            const int norm = (idx == 4 && v == 7) ? 0 : v; // 周日 0/7 归一
            set[norm] = true;
        }
    }
    return set;
}

// 五段全展开；任一段非法返回 false；dom/dow 是否受限（≠*）一并产出
bool cronParse(const QString &expr, QVector<bool> out[5],
               bool *domRestricted, bool *dowRestricted)
{
    const auto fields = expr.split(QRegularExpression(QStringLiteral("\\s+")),
                                   Qt::SkipEmptyParts);
    if (fields.size() != kCronFieldCount)
        return false;
    for (int i = 0; i < kCronFieldCount; i++) {
        out[i] = cronField(fields.at(i), i);
        if (out[i].isEmpty())
            return false;
    }
    if (domRestricted)
        *domRestricted = fields.at(2) != QLatin1String("*");
    if (dowRestricted)
        *dowRestricted = fields.at(4) != QLatin1String("*");
    return true;
}

} // namespace

bool cronValid(const QString &expr)
{
    QVector<bool> out[kCronFieldCount];
    return cronParse(expr, out, nullptr, nullptr);
}

bool cronMatches(const QString &expr, const QDateTime &t)
{
    QVector<bool> set[kCronFieldCount];
    bool domRestricted = false;
    bool dowRestricted = false;
    if (!cronParse(expr, set, &domRestricted, &dowRestricted))
        return false;
    if (!set[0].at(t.time().minute()))
        return false;
    if (!set[1].at(t.time().hour()))
        return false;
    if (!set[3].at(t.date().month()))
        return false;
    const bool domHit = set[2].at(t.date().day());
    const bool dowHit = set[4].at(t.date().dayOfWeek() % 7); // Qt 周一=1…周日=7 → %7 得 0
    // 日与周同时受限取「或」（标准 cron 语义）
    const bool dayOk = (domRestricted && dowRestricted) ? (domHit || dowHit)
        : domRestricted ? domHit
        : dowRestricted ? dowHit
                        : true;
    return dayOk;
}

ScheduledTaskDue dueScheduledTasks(qint64 nowMs,
                                   const QHash<QString, qint64> &lastFired,
                                   bool todoEnabled,
                                   const ScheduleCrons &crons)
{
    ScheduledTaskDue due;
    const QDateTime now = QDateTime::fromMSecsSinceEpoch(nowMs);
    const qint64 minuteBucket = nowMs / 60'000;
    const auto firedThisMinute = [&lastFired, minuteBucket](const QString &kind) -> bool {
        const auto it = lastFired.constFind(kind);
        return it != lastFired.constEnd() && it.value() / 60'000 == minuteBucket;
    };
    due.digest = cronMatches(crons.digest, now) && !firedThisMinute(QStringLiteral("digest"));
    due.todo = todoEnabled && cronMatches(crons.todo, now) &&
               !firedThisMinute(QStringLiteral("todo"));
    due.monthly = cronMatches(crons.monthly, now) && !firedThisMinute(QStringLiteral("monthly"));
    return due;
}

} // namespace agentharness
} // namespace goodybox
