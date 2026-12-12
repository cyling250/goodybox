#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

namespace goodybox {

// ============================================================
// AgentHarness：agent 收件表/发件箱的纯函数域逻辑（T-108 M2，蓝图 §3.1
// L2「core/agentharness 纯函数库」——形状沿用 always-on 计划 §2.1，三件
// 合一收敛为本对文件；模块（AgentInbox/OutboxModule）只做装配与 IO）。
//   * InboxDocument：inbox.json 收件表文档（读写 + 容错）
//   * 退避：1m/5m/15m，3 次进死信（决议 D3）
//   * OutboxPolicy：发件节流（安静时段/日上限）
//   * wake 请求体构造（GAH 网关 POST /wake）
//   * loadInboxDocument：读盘 inbox.json（唯一 IO 例外——目录由调用方注入，
//     域测试对临时目录直测；坏档 .bad 留证，R5-02）
// 其余全部可单测（domain_tests），无 IO 无时钟依赖（时间由调用方传入）。
// ============================================================

namespace agentharness {

// ---- 收件事件（inbox.json 单条）----
struct AgentEvent
{
    QString id;        // uuid
    QString source;    // manual | task | answer | calendar | download
    QString text;
    qint64 createdAtMs = 0;
    QString status = QStringLiteral("pending"); // pending|done|failed|dead
    int tries = 0;
    qint64 nextAttemptMs = 0; // 下次可尝试时刻（退避基点；0=立即可试）
    QString lastError;
};

// ---- inbox.json 整档 ----
struct InboxDocument
{
    int version = 1;
    QVector<AgentEvent> events;
    QHash<QString, qint64> bookmarks; // source → lastAtMs（事件源断点续扫）

    static InboxDocument fromJson(const QByteArray &raw); // 坏档容错：返回空版不抛
    QByteArray toJson() const;                            // 缩进紧凑单行
};

// 读 inbox.json（R5-02：AgentInboxModule 装配壳专用，域测试对临时目录直测）：
// 文件缺失 = 首次使用，空载不留证；坏档（解析失败或根非 object；合法空对象
// {} 与空数组 [] 不算坏档）= 原档改名 .bad 留证后空载（CalendarTaskStore/
// BoxCatalog 同法：先删旧 .bad 再改名，只留最近一份证），防坏档被后续
// persistLocked 无证覆写——未投递事件与死信不再无证丢失。
// *outBadRenamed 回报是否发生留证改名（测试断言用）；改名失败也不抛，
// 原档原地保留、下轮 load 再试。
InboxDocument loadInboxDocument(const QString &dir, bool *outBadRenamed = nullptr);

// ---- 队列摘要计数（批4 O-1：设置页状态行「队列 N · 排定 N」口径；R5-05
// 起「待确认」同库收编为 countReview，状态行三元全部出自本库纯函数）----
struct AgentQueueCounts
{
    int queued = 0;    // 在队：status=pending
    int scheduled = 0; // 排定：pending 且 nextAttemptMs > nowMs（退避未到期）
};
AgentQueueCounts queueCounts(const InboxDocument &inbox, qint64 nowMs);

// 待确认计数（R5-05 收编，与 queueCounts 同为纯函数无 IO）：数 tasks.json
//（TS 侧 gahHome 文档，无本库文档类型，调用方读盘后传解析根）中 tasks[]
// status=="review" 条目数。容错与 GahModule 原内联遍历逐分支等价：tasks 键
// 缺失/非数组=空数组计 0；非 object 条目计 0；坏 JSON 由调用方解析得空根
// 同样计 0
int countReview(const QJsonObject &tasksDocRoot);

// ---- 退避（决议 D3：1m/5m/15m，3 次进死信）----
// tries = 本次失败后累计失败次数；返回下次可尝试时刻的偏移（毫秒）
qint64 nextBackoffMs(int tries);
bool isDead(int tries); // tries >= 3

// ---- 发件节流 ----
struct OutboxPolicyConfig
{
    int quietStartHour = -1; // 安静时段起点（0-23；-1=不启用）
    int quietEndHour = -1;   // 终点（支持跨午夜，如 22→8）
    int dailyLimit = 200;    // 每日通知上限
};
bool inQuietHours(int hour, const OutboxPolicyConfig &cfg);
bool notifyAllowed(int hour, int sentToday, const OutboxPolicyConfig &cfg);

// ---- GAH 网关 wake 请求体（POST /wake {"source","text","dedupKey"?}）----
QByteArray wakeRequestBody(const QString &source, const QString &text,
                           const QString &dedupKey = {});

// ---- CRON 五段（T-116：三件套改 CRON 口径，与用户自定义任务同源）----
// 五段=分 时 日 月 周；支持 *、数字、a-b 区间、a-b/n 步进、*/n、a,b 列表；
// 周字段 0 与 7 都是周日；日与周同时受限取「或」（标准 cron 语义）。
// cronValid=语法合法；cronMatches=时刻命中（本地时区）；非法表达式恒不命中。
bool cronValid(const QString &expr);
bool cronMatches(const QString &expr, const QDateTime &t);

// ---- 两件套调度判定（T-127 批 2，用户批注口径：归纳+待办合并一次 run
// 每 2 小时、月报每晚一次；原三件套的独立待办任务退役）----
// lastFired 取 InboxDocument.bookmarks（键 "digest"/"monthly"，值=上次触发
// 时刻 ms），随收件表持久化。判定口径（CRON）：
//   本地时刻命中各自表达式 且 同一分钟桶内未发过（60s 拍防重）。
// 首启不再补跑——等下一个命中分钟（CRON 标准语义）。
struct ScheduleCrons
{
    QString digest = QStringLiteral("0 */2 * * *"); // 归纳+待办：每 2 小时整
    QString monthly = QStringLiteral("0 21 * * *"); // 月报探查：每晚 21 点
    QStringList paused; // T-147：已暂停任务（"digest"/"monthly"）——到点不唤醒（不烧 token）
};

struct ScheduledTaskDue
{
    bool digest = false;
    bool monthly = false;
};
ScheduledTaskDue dueScheduledTasks(qint64 nowMs,
                                   const QHash<QString, qint64> &lastFired,
                                   const ScheduleCrons &crons = {});

// ---- 内置任务 prompt 生成（T-127 批 2：模板唯一归属随调度判定迁入本库，
// 可单测；AgentInboxModule 只负责到期判定后调本函数入箱）----
// 任务头全部字面值（P-109：日期/时刻绝不给模型推理空间）：
//   「今天是 <date>（当地时间，下同），不是任何其他日期。当前时刻 HH:mm。」
//   归纳任务追加「上次归纳时刻：<date> HH:mm（本次只归纳此后的活动）。」
//   ——取 lastFired["digest"]；不存在或不是今天 → 今天 00:00。
//   调用方必须先读 lastFired（本函数）再写新 bookmark，否则增量基线自参照。
// T-140 用户裁决：归纳待办并入为默认行为（开关退役），附录恒在。
// 「结合上面已取的活动数据与今日日报」；提案制规则逐字保留）。
enum class BuiltinTask
{
    Digest,
    Monthly,
};
QString builtinTaskText(BuiltinTask task, qint64 nowMs,
                        const QHash<QString, qint64> &lastFired);

} // namespace agentharness

} // namespace goodybox
