#include "AgentInboxModule.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

#include "../AppServices.h"
#include "core/hotkey/GlobalHotKey.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "ui/agent/ManualCommandCard.h"

namespace goodybox {

namespace {
constexpr int kDrainBatch = 4;          // 每拍最多投递条数（防突发，清隐同口径）
constexpr qint64 kDueImmediateMs = 0;   // nextAttemptMs<=now 即到期（0=立即可试）
// 内置两件套 prompt 模板已迁 agentharness::builtinTaskText（T-127 批 2）：
// 模板唯一归属随调度判定同库，可单测；本模块只判定到期后调它入箱
} // namespace

AgentInboxModule::AgentInboxModule(QObject *parent)
    : QObject(parent)
{
}

void AgentInboxModule::init(AppServices &services)
{
    m_services = &services;
    loadInbox();

    // 事件源槽：手动指令卡等提交入口（持久 + 即时踢排空，A5 <60s）
    services.submitAgentEvent = [this](const QString &source, const QString &text) {
        enqueue(source, text);
        QTimer::singleShot(100, this, [this] { drain(); });
    };

    // 排空拍：60s 周期（回调毫秒级；网络全异步 QNAM——红线 6）
    m_drainTimer = new QTimer(this);
    m_drainTimer->setInterval(60000);
    connect(m_drainTimer, &QTimer::timeout, this, [this] { drain(); });
    m_drainTimer->start();

    // 三件套调度拍（T-108 M3）：60s 一拍判定（纯函数），到期即入收件表踢
    // 排空；首拍 3s 补跑（init 只装配，红线 6）
    m_scheduleTimer = new QTimer(this);
    m_scheduleTimer->setInterval(60000);
    connect(m_scheduleTimer, &QTimer::timeout, this, [this] { scheduleTick(); });
    m_scheduleTimer->start();
    QTimer::singleShot(3000, this, [this] { scheduleTick(); });

    // 手动指令卡（事件源①）：全局热键唤起，提交入收件表
    m_card = new ManualCommandCard();
    connect(m_card, &ManualCommandCard::submitted, this, [this, &services](const QString &text) {
        if (services.submitAgentEvent)
            services.submitAgentEvent(QStringLiteral("manual"), text);
        if (services.notify)
            services.notify(QStringLiteral("GAH 管家"),
                            QStringLiteral("已投递：%1").arg(text.left(80)));
    });
    services.registerHotKey(
        Settings::instance().agentManualHotKeyVk(),
        Settings::instance().agentManualHotKeyModifiers(),
        [this] {
            // 热键回调在原生事件过滤器栈中直发——GUI 延迟到事件循环（既有先例）
            QTimer::singleShot(0, QCoreApplication::instance(), [this] { m_card->popup(); });
        },
        QStringLiteral("agentManual"));
}

void AgentInboxModule::shutdown()
{
    if (m_drainTimer) {
        m_drainTimer->stop();
        m_drainTimer = nullptr;
    }
    if (m_scheduleTimer) {
        m_scheduleTimer->stop();
        m_scheduleTimer = nullptr;
    }
    if (m_services) {
        m_services->submitAgentEvent = nullptr; // 能力槽撤销防悬垂
    }
    if (m_card) {
        m_card->deleteLater();
        m_card = nullptr;
    }
    persistLocked();
}

void AgentInboxModule::loadInbox()
{
    const QString dir = Paths::agentDataDir();
    QDir().mkpath(dir);
    // 解析/坏档判定/.bad 留证收敛在 loadInboxDocument（R5-02：坏档先改名
    // 留证再空载，后续 persistLocked 不再无证覆写；本壳只管装配）
    m_inbox = agentharness::loadInboxDocument(dir);
}

void AgentInboxModule::persistLocked()
{
    QSaveFile f(Paths::agentDataDir() + QStringLiteral("/inbox.json"));
    if (!f.open(QIODevice::WriteOnly))
        return;
    f.write(m_inbox.toJson());
    f.commit(); // 原子替换（schedule.json 同型）
}

void AgentInboxModule::enqueue(const QString &source, const QString &text)
{
    agentharness::AgentEvent e;
    e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.source = source;
    e.text = text;
    e.createdAtMs = QDateTime::currentMSecsSinceEpoch();
    e.status = QStringLiteral("pending");
    e.nextAttemptMs = kDueImmediateMs;
    m_inbox.events.prepend(e);
    // 收件表上限 200（内存与档双控，蓝图性能红线）：超限走 planEviction 决策
    // 淘汰（批4，替代原 removeLast 静默丢尾）——终态 done/dead 最旧优先，仍
    // 超限才淘汰最旧 pending；下标降序移除保序。有 pending（未投递的活事件）
    // 被淘汰即气泡+日志留痕，绝不静默消失
    const QVector<int> evict = planEviction(m_inbox.events, kInboxMaxEvents);
    int droppedPending = 0;
    for (int idx : evict) {
        if (!isTerminalEventStatus(m_inbox.events.at(idx).status))
            ++droppedPending;
    }
    for (int i = evict.size() - 1; i >= 0; --i)
        m_inbox.events.removeAt(evict.at(i));
    if (droppedPending > 0) {
        qWarning("AgentInboxModule: 收件表超限淘汰 %d 条 pending 事件", droppedPending);
        if (m_services && m_services->notify)
            m_services->notify(QStringLiteral("GAH 管家"),
                               QStringLiteral("收件队列溢出，已丢弃 %1 条待投递事件")
                                   .arg(droppedPending));
    }
    persistLocked();
}

void AgentInboxModule::drain()
{
    if (!m_services || !m_services->gahGatewayUrl)
        return;
    const QString gatewayUrl = m_services->gahGatewayUrl();
    if (gatewayUrl.isEmpty())
        return; // 侧车不在/未握手：本拍跳过（事件留在表内，下拍再试）
    const QUrl url(gatewayUrl);
    const QString origin = QStringLiteral("%1://%2:%3")
                               .arg(url.scheme(), url.host())
                               .arg(url.port());
    const QString token = QUrlQuery(url).queryItemValue(QStringLiteral("token"));
    if (token.isEmpty())
        return;

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    int dispatched = 0;
    for (auto &event : m_inbox.events) {
        if (event.status != QStringLiteral("pending") || event.nextAttemptMs > now)
            continue;
        if (m_inFlight.contains(event.id))
            continue; // 在途（POST 未回）：不重复投（幂等第一道闸）
        if (dispatched >= kDrainBatch)
            break;
        dispatched++;
        postWake(event, origin, token);
    }
    if (dispatched > 0)
        persistLocked();
    updateBadge();
}

void AgentInboxModule::postWake(agentharness::AgentEvent &event, const QString &origin,
                                const QString &token)
{
    if (!m_nam) {
        m_nam = new QNetworkAccessManager(this);
    }
    const QString eventId = event.id; // lambda 捕获值（m_inbox 可能重排）
    m_inFlight.insert(eventId);
    QNetworkRequest req(QUrl(origin + QStringLiteral("/wake")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader(QByteArrayLiteral("Authorization"), "Bearer " + token.toUtf8());
    QNetworkReply *rep = m_nam->post(
        req, agentharness::wakeRequestBody(event.source, event.text, eventId));
    connect(rep, &QNetworkReply::finished, this, [this, rep, eventId] {
        rep->deleteLater();
        m_inFlight.remove(eventId); // 幂等第一道闸解除（第二道=GAH 端 dedupKey）
        agentharness::AgentEvent *event = nullptr;
        for (auto &e : m_inbox.events) {
            if (e.id == eventId) {
                event = &e;
                break;
            }
        }
        if (!event)
            return;
        if (rep->error() == QNetworkReply::NoError) {
            event->status = QStringLiteral("done");
            persistLocked();
            updateBadge();
            return;
        }
        // 失败：退避 1m/5m/15m，3 次进死信（D3）
        event->tries++;
        event->lastError = rep->errorString().left(200);
        if (agentharness::isDead(event->tries)) {
            event->status = QStringLiteral("dead");
        } else {
            event->status = QStringLiteral("pending");
            event->nextAttemptMs =
                QDateTime::currentMSecsSinceEpoch() + agentharness::nextBackoffMs(event->tries);
        }
        persistLocked();
        updateBadge();
    });
}

void AgentInboxModule::updateBadge()
{
    int dead = 0;
    for (const auto &e : m_inbox.events) {
        if (e.status == QStringLiteral("dead"))
            dead++;
    }
    if (m_services && m_services->agentSetDeadLetterBadge)
        m_services->agentSetDeadLetterBadge(dead);
}

// 两件套调度一拍（T-127 批 2 改口径：归纳+待办合并每 2 小时、月报每晚）：
// 判定走 agentharness 纯函数；lastFired 持久在收件表 bookmarks（跨重启不
// 重跑本时段）；到期即入收件表并踢排空
void AgentInboxModule::scheduleTick()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    // 内置两件套 CRON 覆盖（T-116 起，T-127 批 2 收两键）：agentDataDir/
    // builtin-overrides.json——GAH 网关自动化任务页经 GAH_OVERRIDES_FILE
    // 写入（dirty 文件协议同款），此处 30s 缓存读取；缺键走默认
    //（0 */2 * * * / 0 21 * * *）。旧数字键兼容（老 GAH 端遗留）：
    // N 小时→"0 */N * * *"、H 点→"0 H * * *"；todoCron 旧键退役忽略
    if (now - m_ivAtMs >= 30000) {
        m_ivAtMs = now;
        QFile f(Paths::agentDataDir() + QStringLiteral("/builtin-overrides.json"));
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            const auto cronKey = [&o](const QString &k) -> QString {
                const QString v = o.value(k).toString();
                return agentharness::cronValid(v) ? v : QString();
            };
            const auto num = [&o](const QString &k) -> int {
                return static_cast<int>(o.value(k).toDouble(-1));
            };
            if (const QString v = cronKey(QStringLiteral("digestCron")); !v.isEmpty())
                m_sched.digest = v;
            if (const QString v = cronKey(QStringLiteral("monthlyCron")); !v.isEmpty())
                m_sched.monthly = v;
            if (const int n = num(QStringLiteral("digestIntervalHours")); n > 0 && n <= 23)
                m_sched.digest = QStringLiteral("0 */%1 * * *").arg(n);
            if (const int h = num(QStringLiteral("monthlyHour")); h >= 0 && h <= 23)
                m_sched.monthly = QStringLiteral("0 %1 * * *").arg(h);
            // T-147 启停：paused 数组（digest/monthly 子集）——暂停 = 到点不唤醒
            // agent（不烧 token）；恢复后等下一个命中分钟，不补跑
            const QJsonArray pa = o.value(QStringLiteral("paused")).toArray();
            m_sched.paused.clear();
            for (const QJsonValue &p : pa)
                if (p.isString())
                    m_sched.paused.append(p.toString());
        }
    }
    // T-147 启停：paused 的任务到点不入收件表（token 不烧）；bookmarks 也不记，
    // 恢复后等下一个命中分钟自然执行，不补跑
    auto due = agentharness::dueScheduledTasks(now, m_inbox.bookmarks, m_sched);
    if (due.digest && m_sched.paused.contains(QStringLiteral("digest")))
        due.digest = false;
    if (due.monthly && m_sched.paused.contains(QStringLiteral("monthly")))
        due.monthly = false;
    bool fired = false;
    // prompt 全文（含 P-109 字面日期头与「上次归纳时刻」增量基线）由
    // builtinTaskText 生成；bookmarks 旧值必须在其读取之后再写新值
    if (due.digest) {
        enqueue(QStringLiteral("schedule"), agentharness::builtinTaskText(
            agentharness::BuiltinTask::Digest, now, m_inbox.bookmarks));
        m_inbox.bookmarks.insert(QStringLiteral("digest"), now);
        fired = true;
    }
    if (due.monthly) {
        enqueue(QStringLiteral("schedule"), agentharness::builtinTaskText(
            agentharness::BuiltinTask::Monthly, now, m_inbox.bookmarks));
        m_inbox.bookmarks.insert(QStringLiteral("monthly"), now);
        fired = true;
    }
    if (fired) {
        persistLocked();
        QTimer::singleShot(200, this, [this] { drain(); }); // 即时踢排空
    }
}

} // namespace goodybox
