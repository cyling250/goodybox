#include "AgentOutboxModule.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFileSystemWatcher>
#include <QFile>
#include <QTime>
#include <QTimer>

#include "../AppServices.h"
#include "core/agentharness/AgentHarness.h"
#include "core/alwayson/AlwaysOnPolicy.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"

namespace goodybox {

namespace {
constexpr int kNotifyBodyCap = 300; // 气泡正文上限（超长截断，全文在文件里）
} // namespace

AgentOutboxModule::AgentOutboxModule(QObject *parent)
    : QObject(parent)
{
}

void AgentOutboxModule::init(AppServices &services)
{
    m_services = &services;
    m_sentDay = QDate::currentDate();

    const QString outboxDir = Paths::gahHome() + QStringLiteral("/outbox");
    const QString sentDir = outboxDir + QStringLiteral("/sent");
    QDir().mkpath(outboxDir);
    QDir().mkpath(sentDir);

    // watcher 监听叶子目录（非递归，摘要 watcher 同型）；防抖 500ms 合并突发
    m_watcher = new QFileSystemWatcher(this);
    m_watcher->addPath(outboxDir);
    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(500);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this,
            [this] { queueOutboxCheck(); });
    connect(m_debounce, &QTimer::timeout, this, [this] { processOutbox(); });

    // 安静期/上限满的存量文件：60s 重查一拍（回调毫秒级，红线 6）
    m_retryTimer = new QTimer(this);
    m_retryTimer->setInterval(60000);
    connect(m_retryTimer, &QTimer::timeout, this, [this] {
        const QDir dir(Paths::gahHome() + QStringLiteral("/outbox"));
        if (!dir.entryList(QStringList{QStringLiteral("*.md")}).isEmpty())
            processOutbox();
    });
    m_retryTimer->start();

    processOutbox(); // 冷启动存量（上一代进程遗漏的文件）补发
}

// 收口：只停重查定时器。无发布槽可撤（watcher/防抖 timer 均随模块析构，
// R5-06 删原空 if 壳、注释上移至此）
void AgentOutboxModule::shutdown()
{
    if (m_retryTimer) {
        m_retryTimer->stop();
        m_retryTimer = nullptr;
    }
}

void AgentOutboxModule::queueOutboxCheck()
{
    m_debounce->start();
}

void AgentOutboxModule::processOutbox()
{
    if (!m_services || !m_services->notify)
        return;

    // 跨日清零（v1：计数在内存，重启清零——口径见头注释）
    const QDate today = QDate::currentDate();
    if (m_sentDay != today) {
        m_sentDay = today;
        m_sentToday = 0;
    }

    agentharness::OutboxPolicyConfig cfg;
    cfg.quietStartHour = Settings::instance().agentQuietStartHour();
    cfg.quietEndHour = Settings::instance().agentQuietEndHour();
    cfg.dailyLimit = Settings::instance().agentDailyNotifyLimit();
    const int hour = QTime::currentTime().hour();

    // 全屏专注免打扰（Always-On）：开会/全屏看剧/游戏/勿扰模式下暂缓弹出，
    // 文件仍保留在 outbox/，等退出全屏后由 60s 重查自动补发，绝不丢消息
    const auto aoFlags = alwayson::loadAlwaysOnFlags(Paths::gahHome());
    if (aoFlags.focusDnd && alwayson::isSystemBusyForFocusDnd())
        return;

    const QString outboxDir = Paths::gahHome() + QStringLiteral("/outbox");
    const QString sentDir = outboxDir + QStringLiteral("/sent");
    const QStringList files = QDir(outboxDir)
                                  .entryList(QStringList{QStringLiteral("*.md")},
                                             QDir::Files, QDir::Name);
    for (const QString &name : files) {
        if (!agentharness::notifyAllowed(hour, m_sentToday, cfg))
            return; // 安静期/上限满：留待重查（不丢，只延迟）
        const QString fullPath = outboxDir + QStringLiteral("/") + name;
        QFile f(fullPath);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QString body = QString::fromUtf8(f.readAll());
        f.close();
        // 一事一文件：文件名=标题（agent 侧约定），正文截断进气泡
        const QString title = name;
        const QString snippet = body.left(kNotifyBodyCap);
        m_services->notify(QStringLiteral("GAH 管家 · %1").arg(title), snippet);
        // 锁屏离桌通知加密转发至手机（Always-On + E2EE Relay）
        if (aoFlags.lockNotifyForward
            && m_services->isScreenLocked && m_services->isScreenLocked()
            && m_services->relayPushDesktopNotice) {
            m_services->relayPushDesktopNotice(
                QStringLiteral("电脑管家汇报 · %1").arg(title),
                body.left(2000));
        }
        // 「确认送达才算发出」：托盘气泡已发即移 sent/ 台账
        const QString stamped =
            QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-")) + name;
        if (!QFile::rename(fullPath, sentDir + QStringLiteral("/") + stamped)) {
            continue; // 移动失败下拍重查（同文件不会双发前不成立——接受 v1 竞态）
        }
        m_sentToday++;
    }
}

} // namespace goodybox
