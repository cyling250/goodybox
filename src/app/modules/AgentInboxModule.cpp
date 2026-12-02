#include "AgentInboxModule.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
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
    QNetworkRequest req(QUrl(origin + QStringLiteral("/wake")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader(QByteArrayLiteral("Authorization"), "Bearer " + token.toUtf8());
    QNetworkReply *rep = m_nam->post(
        req, agentharness::wakeRequestBody(event.source, event.text));
    connect(rep, &QNetworkReply::finished, this, [this, rep, eventId] {
        rep->deleteLater();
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

} // namespace goodybox
