#pragma once

#include <QByteArray>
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

// ---- 三件套调度判定（T-108 M3：DSH 退役后定时器权威回归 GoodyBox）----
// lastFired 取 InboxDocument.bookmarks（键 "digest"/"monthly"/"todo"，值=上次
// 触发时刻 ms），随收件表持久化。判定口径（T-109 批3 起间隔可调）：
//   digest（记录归纳）—— 距上次 ≥ digestIntervalHours（首启即到期）
//   monthly（月报探查）—— 本日键不同且本地时刻 ≥ monthlyHour 才到期
//   todo（待办自动管理）—— 距上次 ≥ todoIntervalHours 且开关开
struct ScheduleIntervals
{
    int digestIntervalHours = 1;
    int monthlyHour = 4;
    int todoIntervalHours = 1;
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
                                   const ScheduleIntervals &iv = {});

} // namespace agentharness

} // namespace goodybox
