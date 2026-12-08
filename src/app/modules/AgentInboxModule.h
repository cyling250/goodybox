#pragma once

#include "../IFeatureModule.h"
#include "core/agentharness/AgentHarness.h"

#include <algorithm>

#include <QObject>
#include <QSet>
#include <QVector>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace goodybox {

// ---- 收件表上限与超限淘汰决策（批4 抽纯函数，单测与 enqueue 共用；
//      CaptureHistoryJob.h 头部 inline 纯函数先例）----
constexpr int kInboxMaxEvents = 200; // 收件表上限（蓝图性能红线：内存与档双控）

// 终态判定：done（已投递）/ dead（3 次退避后死信）不再投递，超限时可先
// 淘汰；其余（pending/failed 及未知扩展）按活事件保守对待
inline bool isTerminalEventStatus(const QString &status)
{
    return status == QStringLiteral("done") || status == QStringLiteral("dead");
}

// 收件表超限淘汰决策：events 为收件表现序（enqueue prepend——下标 0 最新、
// 越大越旧）。超过 maxEvents 的名额先给终态 done/dead（其中再按最旧优先），
// 仍不足才淘汰最旧的非终态（pending）；返回待淘汰下标集（升序，至多
// size-maxEvents 个）。未超限返回空集；调用方按下标从大到小移除即保序
inline QVector<int> planEviction(const QVector<agentharness::AgentEvent> &events,
                                 int maxEvents = kInboxMaxEvents)
{
    QVector<int> evict;
    const int over = events.size() - maxEvents;
    if (over <= 0)
        return evict; // 恰在限内（含恰 200）：不淘汰
    for (int i = events.size() - 1; i >= 0 && evict.size() < over; --i) {
        if (isTerminalEventStatus(events.at(i).status))
            evict.append(i); // 第一轮：终态最旧优先
    }
    for (int i = events.size() - 1; i >= 0 && evict.size() < over; --i) {
        if (!evict.contains(i))
            evict.append(i); // 第二轮：仍超限才动活事件（最旧优先）
    }
    std::sort(evict.begin(), evict.end()); // 升序输出（调用方降序移除不错位）
    return evict;
}

class ManualCommandCard;

// ============================================================
// agent 收件表模块（T-108 M2，蓝图 §3.1 形状沿用 always-on 计划 §2）：
//   * 收件表持有：%LOCALAPPDATA%/GoodyBox/agent/inbox.json（QSaveFile 原子
//     替换），AppServices.submitAgentEvent 槽入队（手动指令卡等事件源）
//   * 60s 排空拍：到期 pending 合批 ≤4 → 逐条 POST GAH 网关 /wake；
//     200=done；网络失败退避 1m/5m/15m，3 次进死信 → 托盘角标（D3）
//   * 死信每拍重试一次，成功即除名并减角标
//   * 手动指令卡（事件源①）：全局热键 Ctrl+Alt+G 唤起小卡提交（A5：
//     提交→入箱→即时踢排空→<60s 响应）
//   * 两件套接管（T-108 M3 起，T-127 批 2 改口径；DSH 退役）：定时器权威
//     回归 GoodyBox——归纳+待办合并每 2 小时（开关 agentTodoAutoManage 只
//     控制附加段）/月报探查每晚 21 点，prompt 生成=agentharness::
//     builtinTaskText（模板唯一归属，含 P-109 字面日期头）；判定=
//     agentharness::dueScheduledTasks 纯函数，lastFired 持久 bookmarks
// 模块零 include 他人，只走 AppServices 能力槽；跨模块纪律沿用。
// ============================================================
class AgentInboxModule : public QObject, public IFeatureModule
{
    Q_OBJECT
public:
    explicit AgentInboxModule(QObject *parent = nullptr);
    QString id() const override { return QStringLiteral("agentInbox"); }
    void init(AppServices &services) override;
    void shutdown() override;

private:
    void loadInbox();                  // inbox.json 冷恢复（坏档 .bad 留证+空载，逻辑在 loadInboxDocument）
    void persistLocked();              // QSaveFile 原子落盘（调用方持锁语义）
    void enqueue(const QString &source, const QString &text);
    void drain();                      // 60s 排空一拍（回调毫秒级，网络全异步）
    void postWake(agentharness::AgentEvent &event, const QString &origin,
                  const QString &token);
    void updateBadge();                // 死信计数 → 组合根角标槽
    void scheduleTick();               // 三件套调度一拍（判定走纯函数）

    AppServices *m_services = nullptr;
    agentharness::InboxDocument m_inbox;
    QTimer *m_drainTimer = nullptr;      // 60s 排空拍（parent=this）
    QTimer *m_scheduleTimer = nullptr;   // 60s 三件套调度拍（parent=this）
    QNetworkAccessManager *m_nam = nullptr;
    QSet<QString> m_inFlight;            // 在途投递的事件 id（防同拍/邻拍重复 POST）
    agentharness::ScheduleCrons m_sched; // 内置三件套 CRON（builtin-overrides.json，30s 缓存）
    qint64 m_ivAtMs = 0;
    ManualCommandCard *m_card = nullptr; // 手动指令卡（全局单例，热键唤起）
};

} // namespace goodybox
