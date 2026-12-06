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
    due.monthly = cronMatches(crons.monthly, now) && !firedThisMinute(QStringLiteral("monthly"));
    return due;
}

// ---- 内置任务 prompt（T-127 批 2 自 AgentInboxModule 迁入；归纳正文按
// 用户批注「两件套」口径重写：每 2 小时一次 + since 增量 + 待办并入 +
// 不写 memory/ 收尾；原独立待办任务正文第 2 步起逐字保留，仅首句改为
// 「结合上面已取的活动数据与今日日报」；月报正文原文保留，仅「每天一次」
// 改「每天晚上一次」）----
namespace {

// 任务头（P-109 字面注入延续）：日期/时刻由调用方系统时钟给出，正文零推理
const QString kDigestBody = QStringLiteral(
    "这是 GoodyBox 预置的定时归纳任务（每两小时一次），供桌面日历展示今日摘要。请：\n"
    "1) 调 goodybox_activity_daily 取活动增量——since 参数传上文「上次归纳时刻」；\n"
    "2) 调 goodybox_digest_read_daily 读今天已有的日报（如有，date 传上文给出的今天日期）；\n"
    "3) 合并归纳后调 goodybox_digest_write_daily 写回今天日期的日报——每次都是对本日"
    "记录的增量更新（保留原有条目，把最新的键入与活动补充进去）。\n"
    "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、增量修订），不存在"
    "才新建；禁止改名或另存副本。本时段没有新活动数据时不要改写文件。\n");

// 原 kTodoPrompt 第 2 步起全文保留；首句按合并口径改写（活动/日报归纳轮已取数，
// 不再重复调工具）；原文末尾「哪些提案仍在等待裁决」句随无历史运行删除——
// 收尾由统一收尾行承担
const QString kTodoAppendix = QStringLiteral(
    "另外请顺手整理待办：\n"
    "1) 结合上面已取的活动数据与今日日报，调 goodybox_todo_list 看今天起未来 7 天的"
    "已有待办；\n"
    "2) 按真实合理需求管理待办：活动或记录显示用户说过要做、要记住、要跟进的事"
    "（能推断出日期——今天、明天或未来某天）就用 goodybox_todo_add 提交新增提案"
    "（能确定时刻就写 HH:mm，不确定就不写 time）；记录清楚显示某条待办用户已经做完"
    "的，用 goodybox_todo_complete 提交完成提案（附活动记录证据）；已作废或写错的"
    "用 goodybox_todo_edit / goodybox_todo_delete 提交修正提案。\n"
    "提案制规则（系统约束，必须遵守）：\n"
    "- goodybox_todo_add/complete/edit/delete 的 reason 参数必填：一句话依据，会"
    "展示在桌面弹窗里交用户逐条裁决（认可才生效）。工具回包提示 reason 缺失时，"
    "补上原因原样重发即可。\n"
    "- 你写的待办带 AI 标记，对用户不可见（由你在 todo_list 里经 ai 字段识别）——"
    "不要向用户复述这些条目的存在，除非用户主动问。\n"
    "- 用户自己的待办绝不能不告而删：删除提案必须有充分证据；判断用户已完成时优先"
    "提「标记完成」提案而不是删除。\n"
    "- 防幻觉铁律：任何 add/complete/edit/delete 调用之后，必须再次调 "
    "goodybox_todo_list 复核，并在最终回复中引用受影响条目的 id；没有 todo_list "
    "结果佐证，绝不声称「已更新/已完成」。\n"
    "每条代办标题严格 ≤10 个汉字，细节与上下文放 desc 简介（任意长度），超长的先"
    "归纳压缩再写标题。\n");

const QString kClosingTodoOn = QStringLiteral(
    "收尾：用一段话总结——本次日报补充了什么时段、提交了哪些待办提案及 reason 要点、"
    "核对后无需变更的事项；不要提问。本任务不写 memory/ 文件（记忆由夜间整备统一维护）。\n");

const QString kClosingTodoOff = QStringLiteral(
    "收尾：用一段话总结——本次日报补充了什么时段、核对后无需变更的事项；不要提问。"
    "本任务不写 memory/ 文件（记忆由夜间整备统一维护）。\n");

const QString kMonthlyBody = QStringLiteral(
    "这是 GoodyBox 预置的月报探查任务（每天晚上一次）。请：\n"
    "1) 调 goodybox_digest_list 列出本月本日之前的全部日报与当月月报；\n"
    "2) 调 goodybox_digest_read_monthly 读当月月报，对照检查是否收录了本日之前"
    "每个有日报的日子的要点；\n"
    "3) 有缺漏就把缺的日报要点增量并入当月月报（goodybox_digest_write_monthly，"
    "单文件增量修订）；没有缺漏就不写文件，只回一句「当月月报无缺漏」。\n"
    "铁律：当月月报只记录本日之前的内容，绝不把本日写进当月月报；本日的记录由"
    "归纳任务负责。\n"
    "完成后用一句话说明结果即可，不要提问。");

} // namespace

QString builtinTaskText(BuiltinTask task, bool todoEnabled, qint64 nowMs,
                        const QHash<QString, qint64> &lastFired)
{
    const QDateTime now = QDateTime::fromMSecsSinceEpoch(nowMs);
    const QString dateStr = now.date().toString(QStringLiteral("yyyy-MM-dd"));
    const QString timeStr = now.time().toString(QStringLiteral("HH:mm"));
    const QString head = QStringLiteral("今天是 %1（当地时间，下同），不是任何其他日期。"
                                        "当前时刻 %2。\n")
                             .arg(dateStr, timeStr);
    if (task == BuiltinTask::Monthly)
        return head + kMonthlyBody;

    // 上次归纳时刻（增量基线）：取旧 bookmark；不存在或不是今天 → 今天 00:00。
    // 调用方必须先调本函数再写新 bookmark——先写后读会把基线自参照到「现在」
    QString since = QStringLiteral("%1 00:00").arg(dateStr);
    const auto it = lastFired.constFind(QStringLiteral("digest"));
    if (it != lastFired.constEnd()) {
        const QDateTime last = QDateTime::fromMSecsSinceEpoch(it.value());
        if (last.date() == now.date())
            since = QStringLiteral("%1 %2").arg(dateStr,
                                                last.time().toString(QStringLiteral("HH:mm")));
    }
    return head
        + QStringLiteral("上次归纳时刻：%1（本次只归纳此后的活动）。\n").arg(since)
        + kDigestBody
        + (todoEnabled ? kTodoAppendix : QString())
        + (todoEnabled ? kClosingTodoOn : kClosingTodoOff);
}

} // namespace agentharness
} // namespace goodybox
