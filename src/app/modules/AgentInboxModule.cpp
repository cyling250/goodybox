#include "AgentInboxModule.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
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

// ---- 三件套 prompt 模板（T-108 M3 自 DshProvision 末版移植：日报 v6/月报
// v3/待办 v4 逐字保域内步骤，仅去「删除本会话」句——GAH 单时间线无会话
// 生命周期，长上下文由压缩 v1 兜底）----
const QString kDigestPrompt = QStringLiteral(
    "这是 GoodyBox 预置的定时归纳任务，供桌面日历展示今日摘要。请：\n"
    "1) 调 goodybox_activity_daily 取今天（当地时间）的活动数据；\n"
    "2) 调 goodybox_read_daily_digest 读今天已有的日报（如有）；\n"
    "3) 合并归纳后调 goodybox_write_daily_digest 写回今天日期的日报——本任务"
    "每小时执行一次，每次都是对本日记录的增量更新（保留原有条目，把最新的键入"
    "与活动补充进去）。\n"
    "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、增量修订），"
    "不存在才新建；禁止改名或另存副本。本小时没有新活动数据时只回一句「本小时"
    "无新增活动」，不要改写文件。\n"
    "完成后用一句话说明本次增量即可，不要提问。");
const QString kMonthlyPrompt = QStringLiteral(
    "这是 GoodyBox 预置的月报探查任务（每天一次）。请：\n"
    "1) 调 goodybox_digest_list 列出本月本日之前的全部日报与当月月报；\n"
    "2) 调 goodybox_read_monthly_digest 读当月月报，对照检查是否收录了本日之前"
    "每个有日报的日子的要点；\n"
    "3) 有缺漏就把缺的日报要点增量并入当月月报（goodybox_write_monthly_digest，"
    "单文件增量修订）；没有缺漏就不写文件，只回一句「当月月报无缺漏」。\n"
    "铁律：当月月报只记录本日之前的内容，绝不把本日写进当月月报；本日的记录由"
    "每小时归纳任务负责。\n"
    "完成后用一句话说明结果即可，不要提问。");
const QString kTodoPrompt = QStringLiteral(
    "这是 GoodyBox 预置的待办自动管理任务（每小时）。请：\n"
    "1) 调 goodybox_activity_daily 取今天的活动数据、调 goodybox_read_daily_digest"
    " 读今天的记录，从中找出隐含的待办线索（用户说过要做、要记住、要跟进的事）；\n"
    "2) 调 goodybox_todo_list 看今天起未来 7 天的已有代办；\n"
    "3) 增删改查：新线索用 goodybox_todo_add 写入（自行推断它是某年某月某日要做"
    "的事——今天、明天或未来某天；能确定时刻就写 HH:mm，不确定就不写 time 当全天"
    "代办）；记录显示已经做掉的用 goodybox_todo_complete 标记完成；已作废或写错的"
    "用 goodybox_todo_edit / goodybox_todo_delete 修正。\n"
    "纪律：宁少勿滥——只动有证据的代办（用户明确说过或记录明确指向），推断不出"
    "日期的不要硬写；先查已有代办避免重复添加；单次执行新增不超过 5 条；每条代办"
    "标题严格 ≤10 个汉字，细节与上下文放 desc 简介（任意长度，卡片展开可见），超长"
    "的先归纳压缩再写标题（硬约束，桌面日历格子空间有限）；本小时没有可动的就只回"
    "一句「无代办变化」。\n"
    "完成后用一句话说明结果即可，不要提问。");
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
    QFile f(dir + QStringLiteral("/inbox.json"));
    if (f.open(QIODevice::ReadOnly)) {
        m_inbox = agentharness::InboxDocument::fromJson(f.readAll());
    }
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
    // 收件表上限 200（内存与档双控，蓝图性能红线）
    while (m_inbox.events.size() > 200)
        m_inbox.events.removeLast();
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
    int deadCount = 0;
    for (auto &event : m_inbox.events) {
        if (event.status == QStringLiteral("dead"))
            deadCount++;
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

// 三件套调度一拍（T-108 M3）：判定走 agentharness 纯函数；lastFired 持久
// 在收件表 bookmarks（跨重启不重跑本时段）；到期即入收件表并踢排空
void AgentInboxModule::scheduleTick()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    // 内置三件套 CRON 覆盖（T-116 改口径）：agentDataDir/builtin-overrides.json
    // ——GAH 网关自动化任务页经 GAH_OVERRIDES_FILE 写入（dirty 文件协议同
    // 款），此处 30s 缓存读取；缺键走默认（0 * * * * / 0 4 * * * / 0 * * * *）。
    // 旧数字键兼容（老 GAH 端遗留）：N 小时→"0 */N * * *"、H 点→"0 H * * *"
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
            if (const QString v = cronKey(QStringLiteral("todoCron")); !v.isEmpty())
                m_sched.todo = v;
            if (const int n = num(QStringLiteral("digestIntervalHours")); n > 0 && n <= 23)
                m_sched.digest = QStringLiteral("0 */%1 * * *").arg(n);
            if (const int h = num(QStringLiteral("monthlyHour")); h >= 0 && h <= 23)
                m_sched.monthly = QStringLiteral("0 %1 * * *").arg(h);
            if (const int n = num(QStringLiteral("todoIntervalHours")); n > 0 && n <= 23)
                m_sched.todo = QStringLiteral("0 */%1 * * *").arg(n);
        }
    }
    const auto due = agentharness::dueScheduledTasks(
        now, m_inbox.bookmarks, Settings::instance().agentTodoAutoManage(), m_sched);
    bool fired = false;
    // 日期字面注入（P-109）：模型会模仿历史里的旧日期（2026-02-14 事件），
    // 「今天」绝不能靠推理——prompt 首行携带字面日期
    const QString dateLine = QStringLiteral("今天是 %1（当地时间，下同），不是任何其他日期。")
                                 .arg(QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")));
    const auto fire = [&](const QString &kind, const QString &text) {
        m_inbox.bookmarks.insert(kind, now);
        enqueue(QStringLiteral("schedule"), dateLine + text);
        fired = true;
    };
    if (due.digest)
        fire(QStringLiteral("digest"), kDigestPrompt);
    if (due.monthly)
        fire(QStringLiteral("monthly"), kMonthlyPrompt);
    if (due.todo)
        fire(QStringLiteral("todo"), kTodoPrompt);
    if (fired) {
        persistLocked();
        QTimer::singleShot(200, this, [this] { drain(); }); // 即时踢排空
    }
}

} // namespace goodybox
