#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QString>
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
// 全部可单测（domain_tests），无 IO 无时钟依赖（时间由调用方传入）。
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

// ---- 队列摘要计数（批4 O-1：设置页状态行「队列 N · 排定 N」口径）----
// 只计 inbox 文档能承载的两元：「待确认」来自 TS 侧 gahHome/tasks.json 的
// review 条目，不属本库文档类型，由调用方（GahModule）另行计数
struct AgentQueueCounts
{
    int queued = 0;    // 在队：status=pending
    int scheduled = 0; // 排定：pending 且 nextAttemptMs > nowMs（退避未到期）
};
AgentQueueCounts queueCounts(const InboxDocument &inbox, qint64 nowMs);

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

// ---- 三件套调度判定（T-108 M3 权威回归 GoodyBox；T-116 改 CRON 口径）----
// lastFired 取 InboxDocument.bookmarks（键 "digest"/"monthly"/"todo"，值=上次
// 触发时刻 ms），随收件表持久化。判定口径（CRON）：
//   本地时刻命中各自表达式 且 同一分钟桶内未发过（60s 拍防重）；
//   todo 另受开关闸。首启不再补跑——等下一个命中分钟（CRON 标准语义）。
struct ScheduleCrons
{
    QString digest = QStringLiteral("0 * * * *");   // 记录归纳：每小时整
    QString monthly = QStringLiteral("0 4 * * *");  // 月报探查：每日 4 点
    QString todo = QStringLiteral("0 * * * *");     // 待办自动管理：每小时整
};

struct ScheduledTaskDue
{
    bool digest = false;
    bool monthly = false;
    bool todo = false;
};
ScheduledTaskDue dueScheduledTasks(qint64 nowMs,
                                   const QHash<QString, qint64> &lastFired,
                                   bool todoEnabled,
                                   const ScheduleCrons &crons = {});

} // namespace agentharness

} // namespace goodybox
