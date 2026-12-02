#include "DshModule.h"

#include <QCoreApplication>
#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QFileSystemWatcher>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

#include "../AppServices.h"
#include "core/hotkey/GlobalHotKey.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "dsh/DshProvision.h"

namespace goodybox {

namespace {

// 数据目录口径唯一出口 core/paths/Paths.h（P1-1 收口）；QStandardPaths 已无
// 直接使用（桌面端安装位口径随 T-104 网页版形态退役）

// 网页 DSH sidecar stdout 里的本机地址行（dsh web: http://127.0.0.1:<port>/
// ?token=<token>）；token 每次启动随机，裸路径 401，必须整串捕获
const QRegularExpression kWebUrlRegex(
    QStringLiteral("dsh web: (https?://127\\.0\\.0\\.1:\\d+/\\?token=\\S+)"));

// 托管预置（patch/人格/工作区/调度/迁移）在 modules/dsh/DshProvision
//（P1-2：本模块只留唤起/保活/摘要监听，init 调 DshProvision::ensureDesktopIntegration）

} // namespace

// 仅作 QObject 接线中枢；子对象经父子关系随模块析构
DshModule::DshModule(QObject *parent)
    : QObject(parent)
{
}

void DshModule::init(AppServices &services)
{
    m_services = &services;

    // 呼出热键：默认 Ctrl+G（「删球留热键」裁决；T-097 起设置页可配
    // hotkey/dshVk|dshMod，旧 ini dsh/hotkey* 遗留键仍不读）
    services.registerHotKey(Settings::instance().dshHotKeyVk(),
                            Settings::instance().dshHotKeyModifiers(), [this] {
        // 热键回调在 GlobalHotKey 原生事件过滤器栈中直发——GUI 操作延迟到
        // 事件循环（PinModule/CaptureModule singleShot 先例）
        QTimer::singleShot(0, QCoreApplication::instance(), [this] { openChat(); });
    }, QStringLiteral("dsh"));

    services.dshOpenChat = [this] { openChat(); };

    // T-089：设置页「待办自动管理」开关切换 → 即时同步托管 schedule（桌面端
    // 运行中会静默跳过，下次 GoodyBox 启动补同步——既有预置纪律）
    services.dshSyncTodoAutoManage = [] {
        DshProvision::ensureScheduledTasksOnDisk(
            Settings::instance().dshTodoAutoManage());
    };
    // T-089 批注：设置页「DSH 随 GoodyBox 常驻」开关切换 → 立即启停看门狗
    //（开时顺手保活一拍，不在的 sidecar 即刻拉起）
    services.dshSetDesktopKeepAlive = [this](bool on) {
        if (!m_keepAliveTimer)
            return;
        if (on) {
            m_keepAliveTimer->start();
            keepWebAlive();
        } else {
            m_keepAliveTimer->stop();
        }
    };

    // T-089 批注沿袭（宿主换 sidecar）：init 预置链跑完（DSH 不在跑时
    // schedule 三件套已同步落盘）再延迟 3s 首次拉起；60s 看门狗常驻断活
    // 补拉（开关默认开）。常驻轻定时器对齐日历秒时钟先例（红线 6：回调=
    // 进程快照毫秒级）
    if (!m_keepAliveTimer) {
        m_keepAliveTimer = new QTimer(this);
        m_keepAliveTimer->setInterval(60000);
        connect(m_keepAliveTimer, &QTimer::timeout, this,
                [this] { keepWebAlive(); });
    }
    if (Settings::instance().dshDesktopKeepAlive()) {
        m_keepAliveTimer->start();
        QTimer::singleShot(3000, this, [this] { keepWebAlive(); });
    }

    // T-067：工作摘要查询槽（桌面日历消费）——路径即存在性，内容由消费方读。
    // 文件约定路径 dsh/daily|monthly/，M2 起 dsh 定时任务经 MCP 桥写入续命
    services.dshDailyDigestPath = [](int y, int m, int d) {
        const QDate date(y, m, d);
        if (!date.isValid())
            return QString();
        const QString p = Paths::digestDir() + QStringLiteral("/daily/")
                          + date.toString(QStringLiteral("yyyy-MM-dd"))
                          + QStringLiteral(".md");
        return QFile::exists(p) ? p : QString();
    };
    services.dshMonthlyDigestPath = [](int y, int m) {
        const QDate date(y, m, 1); // 日取 1 仅校验年月合法
        if (!date.isValid())
            return QString();
        const QString p = Paths::digestDir() + QStringLiteral("/monthly/")
                          + date.toString(QStringLiteral("yyyy-MM"))
                          + QStringLiteral(".md");
        return QFile::exists(p) ? p : QString();
    };

    // T-078 M1：桌面端集成预置（patch/人格/工作区/调度/迁移，P1-2 拆至
    // DshProvision） + 摘要落盘监听
    DshProvision::ensureDesktopIntegration();
    ensureDigestWatcher();
}

// 退出前收口：能力槽撤销防悬垂；连带退出我们 tools 树的网页 sidecar 与
// mcp-server（T-104，先杀 mcp-manager 母体再收 server，P-075 镜像）+ 遗留
// 运行中的安装位桌面端（T-093 契约沿袭，2026-12-01 用户指示）。保活看门狗
// 已停表且随本进程消亡——退出后不会有任何机制复活 DSH 宿主
void DshModule::shutdown()
{
    if (m_keepAliveTimer) {
        m_keepAliveTimer->stop(); // parent=this，本体随模块析构
        m_keepAliveTimer = nullptr;
    }
    if (m_services) {
        m_services->dshOpenChat = nullptr;
        m_services->dshSyncTodoAutoManage = nullptr; // T-089
        m_services->dshSetDesktopKeepAlive = nullptr; // T-089 批注
    }
    const QString mcpServer = QCoreApplication::applicationDirPath()
                              + QStringLiteral("/goodybox_mcp_server.exe");
    DshProvision::shutdownOurWebDsh(mcpServer);
    DshProvision::shutdownOurDesktop(mcpServer);
}

// ---- 网页 DSH sidecar（T-104）与保活看门狗（T-089 批注沿袭）----

// sidecar 在跑则无事；否则以 DSH_HOME=托管家 注入静默拉起（恒 --no-open，
// 浏览器只经 openChat 的 URL 路径打开）。作为 GoodyBox 子进程持有以便捕获
// stdout 里的带 token 地址；Windows 下父死子活（无 job object），GoodyBox
// 崩溃时 sidecar 存活续跑托管任务，退出路径才显式收口
void DshModule::ensureWebDsh()
{
    const QString node = DshProvision::webDshNodeExe();
    const QString binJs = DshProvision::webDshBinJs();
    if (node.isEmpty() || binJs.isEmpty()) {
        static bool warned = false; // 看门狗 60s 一拍，缺失告警只发一次
        if (!warned) {
            warned = true;
            qWarning("DshModule: 网页 DSH 运行时未部署（tools/node、tools/dsh）"
                     "——开发仓库先跑 scripts/install_dsh.py");
        }
        return;
    }
    if (!m_webDsh) {
        m_webDsh = new QProcess(this);
#ifdef Q_OS_WIN
        m_webDsh->setCreateProcessArgumentsModifier(
            [](QProcess::CreateProcessArguments *args) {
                args->flags |= 0x08000000; // CREATE_NO_WINDOW：node 是控制台
                                           // 程序，防拉起时弹黑窗
            });
#endif
        m_webDsh->setProgram(node);
        m_webDsh->setArguments({ binJs, QStringLiteral("web"),
                                 QStringLiteral("--no-open") });
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("DSH_HOME"), Paths::dshHome());
        m_webDsh->setProcessEnvironment(env);
        // cwd = tools/dsh（bin.js 上四级），对齐 CLI 对 profile 相对资源的假设
        m_webDsh->setWorkingDirectory(
            QDir::cleanPath(QFileInfo(binJs).absolutePath()
                            + QStringLiteral("/../../../..")));
        connect(m_webDsh, &QProcess::readyReadStandardOutput, this, [this] {
            const QRegularExpressionMatch m =
                kWebUrlRegex.match(QString::fromUtf8(m_webDsh->readAllStandardOutput()));
            if (!m.hasMatch())
                return;
            m_webUrl = m.captured(1);
            qInfo("DshModule: 网页 DSH 就绪 %s", qUtf8Printable(m_webUrl));
            if (m_openWhenReady) {
                m_openWhenReady = false;
                QDesktopServices::openUrl(QUrl(m_webUrl));
            }
        });
    }
    if (DshProvision::dshWebRunning())
        return; // 自家在跑（或孤儿待下拍接管重建，见 keepWebAlive）
    m_webDsh->start();
    qInfo("DshModule: DSH 宿主不在，网页版已后台拉起");
}

void DshModule::keepWebAlive()
{
    if (!Settings::instance().dshDesktopKeepAlive())
        return;
    const QString mcpServer = QCoreApplication::applicationDirPath()
                              + QStringLiteral("/goodybox_mcp_server.exe");
    if (DshProvision::dshWebRunning()) {
        if (m_webDsh && m_webDsh->state() != QProcess::NotRunning) {
            // 自家 sidecar 在跑：无事（快照+路径认亲，毫秒级）+ 会话清隐一拍
            if (!m_webUrl.isEmpty())
                prunePreviousRunSessions();
            return;
        }
        // 孤儿（上一代 GoodyBox 崩溃遗留，父死子活）：本会话拿不到它的
        // stdout/token，唤起链残缺——收掉重建，只走一次（收口不净则下拍再试）
        DshProvision::shutdownOurWebDsh(mcpServer);
        return;
    }
    ensureWebDsh(); // 不在=静默补拉（--no-open，绝不弹浏览器打扰）
}

// ---- 会话清隐（T-104 追加）：把上一轮托管投递的会话经网关归档 ----
//
// 网关协议（tools/dsh dsh-client-connection 实测破译）：token 换 cookie
// （GET /?token=<t> 303 Set-Cookie dsh-auth-<nonce>），RPC = POST
// /api/<endpoint>，body {"type":"client-request","rpcId":<uuid>,
// "method":"workspace/archiveSession","payload":{"args":{"request":
// {"sessionId":<id>}}}}；响应 {"result":{"ok":true,...}}。
// 归档语义 = 从工作区列表消失、日志文件保留（产品口径日志永不物理删除）。
// 候选 = workspace.sessionIds ∩ schedule 引用集 − 已归档 − 置顶 − 本轮在用
//（lastDelivery/pendingDelivery 的 targetSessionId）；每拍最多 4 个防突发。
// 两阶段：认证一拍（cookie 异步入罐）→ 归档一拍；401 = cookie 失效
//（sidecar 重启换 token），重认证自愈。
void DshModule::prunePreviousRunSessions()
{
    if (!m_webNam) {
        m_webNam = new QNetworkAccessManager(this);
        m_webNam->setCookieJar(new QNetworkCookieJar(m_webNam)); // 所有权移交
        m_webNam->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    }
    const QUrl url(m_webUrl);
    const QString origin = QStringLiteral("%1://%2:%3")
                               .arg(url.scheme(), url.host())
                               .arg(url.port());
    const QString token = QUrlQuery(url).queryItemValue(QStringLiteral("token"));
    if (token.isEmpty())
        return;

    // ---- 两家 store：候选集计算（60s 一拍 ~60KB，主线程可忽略）----
    const QString home = Paths::dshHome();
    QSet<QString> refs, prot;
    {
        QFile f(home + QStringLiteral("/storages/schedule.json"));
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject tasks = QJsonDocument::fromJson(f.readAll())
                                          .object()[QStringLiteral("tables")]
                                          .toObject()[QStringLiteral("tasks")]
                                          .toObject();
            for (const auto &tv : tasks) {
                const QJsonObject t = tv.toObject();
                const auto addRef = [&refs](const QJsonValue &v) {
                    const QString s = v.toString();
                    if (!s.isEmpty())
                        refs.insert(s);
                };
                const QJsonObject ld = t[QStringLiteral("lastDelivery")].toObject();
                addRef(ld[QStringLiteral("targetSessionId")]);
                prot.insert(ld[QStringLiteral("targetSessionId")].toString());
                const QJsonObject pd = t[QStringLiteral("pendingDelivery")].toObject();
                addRef(pd[QStringLiteral("targetSessionId")]);
                prot.insert(pd[QStringLiteral("targetSessionId")].toString());
                for (const auto &r : t[QStringLiteral("deliveryHistory")]
                                        .toObject()[QStringLiteral("records")]
                                        .toArray())
                    addRef(r.toObject()[QStringLiteral("targetSessionId")]);
                for (const auto &x : t[QStringLiteral("involvedSessionIds")].toArray())
                    addRef(x);
            }
        }
    }
    QSet<QString> sessions, archived, pinned;
    {
        QFile f(home + QStringLiteral("/storages/workspace.json"));
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
            const QJsonObject glob = root[QStringLiteral("global")].toObject();
            for (const auto &v : glob[QStringLiteral("archivedSessionIds")].toArray())
                archived.insert(v.toString());
            for (const auto &v : glob[QStringLiteral("pinnedSessionIds")].toArray())
                pinned.insert(v.toString());
            const QJsonObject wss = root[QStringLiteral("tables")]
                                        .toObject()[QStringLiteral("workspaces")]
                                        .toObject();
            for (const auto &wv : wss)
                for (const auto &v : wv.toObject()[QStringLiteral("sessionIds")].toArray())
                    sessions.insert(v.toString());
        }
    }
    QStringList candidates;
    for (const QString &id : sessions) {
        if (refs.contains(id) && !archived.contains(id) && !pinned.contains(id)
            && !prot.contains(id))
            candidates.append(id);
        if (candidates.size() >= 4)
            break; // 每拍上限，防积压突发
    }
    if (candidates.isEmpty())
        return;

    // ---- 两阶段：先认证一拍（cookie 异步入罐），下一拍起归档 ----
    if (!m_webAuthed) {
        QNetworkRequest auth(QUrl(origin + QStringLiteral("/?token=") + token));
        auth.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                          QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply *rep = m_webNam->get(auth);
        connect(rep, &QNetworkReply::finished, this, [this, rep] {
            rep->deleteLater();
            m_webAuthed = rep->error() == QNetworkReply::NoError;
            if (!m_webAuthed)
                qWarning("DshModule: DSH 网关认证失败：%s",
                         qUtf8Printable(rep->errorString()));
        });
        return;
    }

    // ---- 归档 POST（async fire-and-forget）----
    for (const QString &id : candidates) {
        const QJsonObject body{
            {QStringLiteral("type"), QStringLiteral("client-request")},
            {QStringLiteral("rpcId"),
             QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {QStringLiteral("method"), QStringLiteral("workspace/archiveSession")},
            {QStringLiteral("payload"),
             QJsonObject{{QStringLiteral("args"),
                          QJsonObject{{QStringLiteral("request"),
                                       QJsonObject{{QStringLiteral("sessionId"), id}}}}}}}};
        QNetworkRequest req(QUrl(origin + QStringLiteral("/api/workspace/archiveSession")));
        req.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));
        QNetworkReply *rep = m_webNam->post(
            req, QJsonDocument(body).toJson(QJsonDocument::Compact));
        connect(rep, &QNetworkReply::finished, this, [this, rep, id] {
            rep->deleteLater();
            if (rep->error() == QNetworkReply::AuthenticationRequiredError) {
                m_webAuthed = false; // cookie 失效（sidecar 重启换 token），重认证
                return;
            }
            if (rep->error() != QNetworkReply::NoError) {
                qWarning("DshModule: 归档会话 %s 失败：%s", qUtf8Printable(id),
                         qUtf8Printable(rep->errorString()));
                return;
            }
            qInfo("DshModule: 已归档上一轮托管会话 %s", qUtf8Printable(id));
        });
    }
}

// 日报/月报落盘 → 摘要缓存刷新（T-083 修复「有记录」不出现）：dsh agent
// 在独立进程写 dsh/daily|monthly，无跨进程通知；QFileSystemWatcher 非递归，
// 直接监听叶子目录，防抖 500ms 后广播 dshSummariesChanged（CalendarModule
// 接线 → refreshSummaries(true) 全量重建）
void DshModule::ensureDigestWatcher()
{
    auto *digestWatcher = new QFileSystemWatcher(this);
    for (const QString &sub : {QStringLiteral("daily"), QStringLiteral("monthly")}) {
        const QString dir = Paths::digestDir() + QStringLiteral("/") + sub;
        QDir().mkpath(dir);
        digestWatcher->addPath(dir);
    }
    auto *digestDebounce = new QTimer(this);
    digestDebounce->setSingleShot(true);
    digestDebounce->setInterval(500);
    connect(digestWatcher, &QFileSystemWatcher::directoryChanged, this,
            [digestDebounce] { digestDebounce->start(); });
    connect(digestDebounce, &QTimer::timeout, this, [this] {
        if (m_services)
            emit m_services->dshSummariesChanged();
    });
}

// 唯一唤起点（T-104）：开浏览器到网页 DSH。sidecar 在跑且 URL 已知 → 直接
// 打开；不在 → ensureWebDsh 拉起，URL 从 stdout 捕获就绪后自动补开
//（m_openWhenReady）。运行时未部署只 qWarning（dev 仓库跑 install_dsh.py）
void DshModule::openChat()
{
    m_openWhenReady = true;
    ensureWebDsh();
    if (!m_webUrl.isEmpty()) {
        m_openWhenReady = false;
        QDesktopServices::openUrl(QUrl(m_webUrl));
    }
}

} // namespace goodybox
