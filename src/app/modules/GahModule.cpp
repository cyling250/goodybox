#include "GahModule.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h> // 孤儿判定：OpenProcess / GetExitCodeProcess

#include <QDate>
#include <QDateTime>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileSystemWatcher>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include "../AppServices.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"

namespace goodybox {

namespace {

// pid 存活判定（孤儿收口用）：OpenProcess + 退出码探查，毫秒级
bool pidAlive(qint64 pid)
{
#ifdef Q_OS_WIN
    const HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                   static_cast<DWORD>(pid));
    if (!h)
        return false;
    DWORD code = 0;
    const bool alive =
        !::GetExitCodeProcess(h, &code) || code == STILL_ACTIVE;
    ::CloseHandle(h);
    return alive;
#else
    Q_UNUSED(pid);
    return false;
#endif
}

// sidecar stdout 里的网关地址行（src/main.ts：gah gateway: http://127.0.0.1:
// <port>/?token=<token>）；token 每次启动随机，裸路径 401，必须整串捕获
const QRegularExpression kGatewayUrlRegex(
    QStringLiteral("gah gateway: (https?://127\\.0\\.0\\.1:\\d+/\\?token=\\S+)"));

// GAH 源根（src/main.ts 所在包）：①GOODYBOX_GAH_ROOT 覆盖 ②开发树
//（exe 在 build/Release，上两级=仓库根 /gah）③同目录 /gah（打包位预留）
QString gahSourceRoot()
{
    const QString overrideRoot = qEnvironmentVariable("GOODYBOX_GAH_ROOT");
    if (!overrideRoot.isEmpty())
        return overrideRoot;
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates{
        QDir::cleanPath(appDir + QStringLiteral("/../..") + QStringLiteral("/gah")),
        appDir + QStringLiteral("/gah"),
    };
    for (const QString &candidate : candidates) {
        if (QFileInfo::exists(candidate + QStringLiteral("/src/main.ts")))
            return candidate;
    }
    return {};
}

// node 解析：三级——①GOODYBOX_GAH_NODE 覆盖 ②随包副本 gah-node/node.exe
//（打包位：ISCC 前由 scripts/pack_gah_runtime.py 铺入 build/Release）③系统
// PATH 的 node。**不走 tools/node**：旧 DSH 共链时代怕跨模块误判，DSH 已
// 退役，随包副本独立目录不与他人共用。须 Node ≥24 原生跑 TS
QString gahNodeExe()
{
    const QString overrideNode = qEnvironmentVariable("GOODYBOX_GAH_NODE");
    if (!overrideNode.isEmpty())
        return overrideNode;
    const QString bundled = QCoreApplication::applicationDirPath()
                            + QStringLiteral("/gah-node/node.exe");
    if (QFileInfo::exists(bundled))
        return bundled;
    return QStringLiteral("node");
}

} // namespace

GahModule::GahModule(QObject *parent)
    : QObject(parent)
{
}

void GahModule::init(AppServices &services)
{
    m_services = &services;

    // DSH 退役清场（T-108 M3，一次性后台分离执行）：上一代遗留的 tools/dsh
    // web sidecar 收口（@deepseek-ai 标记认亲——我们的 GAH node 无此标记不
    // 误伤）。幂等，每次启动扫一遍把退役进程清干净
    QTimer::singleShot(5000, this, [] {
        QProcess::startDetached(QStringLiteral("powershell.exe"),
            {QStringLiteral("-NoProfile"), QStringLiteral("-Command"),
             QStringLiteral("Get-CimInstance Win32_Process -Filter \"Name='node.exe'\" | "
                            "Where-Object { $_.CommandLine -like '*@deepseek-ai*' } | "
                            "ForEach-Object { Stop-Process -Id $_.ProcessId -Force }")});
    });

    // Ctrl+G 唤起三视图（T-087 热键保留，T-108 M3 语义切 GAH；键位沿用 dsh
    // 配置键与注册名，快捷键设置卡 rebind 兼容不变）
    services.registerHotKey(
        Settings::instance().dshHotKeyVk(),
        Settings::instance().dshHotKeyModifiers(),
        [this] {
            QTimer::singleShot(0, QCoreApplication::instance(), [this] {
                if (m_services && m_services->gahOpenChat)
                    m_services->gahOpenChat();
            });
        },
        QStringLiteral("dsh"));

    // 工作摘要查询槽与落盘监听（自 DshModule 移植，T-108 M3 接管）：GAH
    // agent 经 goodybox_* 域工具写 digest 约定路径，桌面日历照旧消费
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
        const QDate date(y, m, 1);
        if (!date.isValid())
            return QString();
        const QString p = Paths::digestDir() + QStringLiteral("/monthly/")
                          + date.toString(QStringLiteral("yyyy-MM"))
                          + QStringLiteral(".md");
        return QFile::exists(p) ? p : QString();
    };
    ensureDigestWatcher();

    // 探针自检（诊断探针门控口径同 MainWindow）：仅 GOODYBOX_PROBE=1 时，
    // 网关就绪后自动 wake 一声并轮询回复——M0 验收演示路径，常态零打扰
    m_probeWakePending =
        qEnvironmentVariable("GOODYBOX_PROBE") == QStringLiteral("1");

    // 智能体页设置联动（T-119）：大模型 API 组（key/baseURL/model）变更 →
    // GAH config.json 重写 + 侧车热重启（env 注入新 key + config 重载）。
    // 首次调用为初值快照：只在 config.json 与 ini 发散时写盘，不触发重启
    //（首拉侧车即读新 config）。仅 OpenAI 兼容格式联动（anthropic 非 GAH 协议面）
    // 首次直接同步（boot 快照+写盘，首拉侧车即读新档）；此后变更走 3s 去抖
    //——即时保存语义下逐字输入会连发广播，去抖合并后侧车只热重启一次
    syncProviderConfig();
    m_cfgSyncDebounce = new QTimer(this);
    m_cfgSyncDebounce->setSingleShot(true);
    m_cfgSyncDebounce->setInterval(3000);
    connect(m_cfgSyncDebounce, &QTimer::timeout, this, [this] { syncProviderConfig(); });
    connect(&services, &AppServices::settingsChanged, this,
            [this] { m_cfgSyncDebounce->start(); });

    // 设置页双槽（T-108 整页重写）：总开关（开=启看门狗并立即保活一拍；
    // 关=停看门狗并收口侧车——GAH 无手动唤起面，关停即完全停摆）与
    // 状态行（1s 轮询读，进程内枚举拼装毫秒级）
    services.gahSetKeepAlive = [this](bool on) {
        if (!m_keepAliveTimer)
            return;
        if (on) {
            m_keepAliveTimer->start();
            keepAlive();
        } else {
            m_keepAliveTimer->stop();
            shutdownSidecar();
        }
    };
    services.gahEngineStatus = [this]() -> QString {
        QString base;
        if (m_gah && m_gah->state() != QProcess::NotRunning) {
            base = m_gatewayUrl.isEmpty()
                       ? QStringLiteral("启动中 · 等待网关握手")
                       : QStringLiteral("运行中 · 网关已就绪");
        } else {
            base = Settings::instance().gahKeepAlive()
                       ? QStringLiteral("未运行 · 看门狗待拉起")
                       : QStringLiteral("已停用");
        }
        const QString summary = queueSummary();
        return summary.isEmpty() ? base : base + QStringLiteral(" · ") + summary;
    };
    // 网关地址槽（收件表模块投递 /wake 用；空串=侧车不在或未握手）
    services.gahGatewayUrl = [this]() -> QString { return m_gatewayUrl; };
    // 三视图唤起（设置页对话入口卡）：URL 已知直接开浏览器；未知先拉起、
    // 捕获行就绪后补开（DshModule openChat 同型）
    services.gahOpenChat = [this] {
        m_openWhenReady = true;
        ensureGah();
        if (!m_gatewayUrl.isEmpty()) {
            m_openWhenReady = false;
            QDesktopServices::openUrl(QUrl(m_gatewayUrl));
        }
    };

    // 保活看门狗（照 DshModule T-089 批注沿袭）：init 只装配（红线 6），
    // 3s 后首拍拉起，60s 周期断活补拉。回调=进程快照毫秒级
    if (!m_keepAliveTimer) {
        m_keepAliveTimer = new QTimer(this);
        m_keepAliveTimer->setInterval(60000);
        connect(m_keepAliveTimer, &QTimer::timeout, this, [this] { keepAlive(); });
    }
    if (Settings::instance().gahKeepAlive()) {
        m_keepAliveTimer->start();
        QTimer::singleShot(3000, this, [this] { keepAlive(); });
    }
}

void GahModule::shutdown()
{
    m_shuttingDown = true; // T-118：teardown 期间的派发点（waitForFinished 等）
                           // 不得再补拉——反装配中复活的侧车会拖死退出路径
    if (m_keepAliveTimer) {
        m_keepAliveTimer->stop(); // parent=this，本体随模块析构
        m_keepAliveTimer = nullptr;
    }
    shutdownSidecar();
}

// 连带收口自家 sidecar：JSONL 追加式存储强杀安全（对齐 DSH 口径）；撤销
// 设置页双槽防悬垂。退出路径与总开关关停共用；**/T 杀进程树**——node 的
// 子进程 mcp_server 随树收口（架构核对 2026-12-02：QProcess::kill 只杀
// node 本体，mcp_server 会成孤儿）。退出后无看门狗，不会有机制复活 GAH
// 智能体页设置联动（T-119）：translate 组（key/baseURL/model）→ GAH
// config.json provider 节（id 按 baseURL 逐商映射；thinking/contextTokens
// 保留既有档），发散才写盘；侧车在跑且三元组有变 → 热重启（env 新 key +
// config 重载）。修复：换 GLM key 后侧车仍持旧 env 打 deepseek 端点 → 401
void GahModule::syncProviderConfig()
{
    if (!m_services || m_shuttingDown)
        return;
    Settings &st = Settings::instance();
    const QString key = st.apiKey();
    const QString url = st.apiBaseUrl();
    const QString model = st.apiModel();
    // 初值快照口径：首次调用只记不判（boot 时 config.json 若与 ini 发散，
    // 由下方写盘收敛，首拉侧车即读新档——不算「变更」）
    const bool bootSnapshot = m_appliedKey.isEmpty() && m_appliedUrl.isEmpty()
                              && m_appliedModel.isEmpty();
    const bool changed = !bootSnapshot &&
                         (key != m_appliedKey || url != m_appliedUrl || model != m_appliedModel);
    if (st.apiFormat() != QStringLiteral("openai")) {
        m_appliedKey = key;
        m_appliedUrl = url;
        m_appliedModel = model;
        return; // anthropic 非 GAH 协议面：保留既有 config.json 不动
    }
    const QString cfgPath = Paths::gahHome() + QStringLiteral("/config.json");
    const QJsonObject existing = QJsonDocument::fromJson(
                                     [&] {
                                         QFile f(cfgPath);
                                         return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
                                     }())
                                     .object();
    const QJsonObject oldProvider = existing.value(QStringLiteral("provider")).toObject();

    // id 按 baseURL 逐商映射（思考强度 mapping 依赖 preset id）
    QString id = oldProvider.value(QStringLiteral("id")).toString(QStringLiteral("deepseek"));
    const QString host = url.toLower();
    if (host.contains(QStringLiteral("bigmodel")))
        id = QStringLiteral("glm");
    else if (host.contains(QStringLiteral("deepseek")))
        id = QStringLiteral("deepseek");
    else if (host.contains(QStringLiteral("openai.com")))
        id = QStringLiteral("openai");

    QJsonObject provider = oldProvider; // thinking/contextTokens/apiKeyEnv 保留
    provider[QStringLiteral("id")] = id;
    provider[QStringLiteral("baseURL")] = url;
    provider[QStringLiteral("model")] = model;
    provider[QStringLiteral("apiKeyEnv")] =
        oldProvider.value(QStringLiteral("apiKeyEnv")).toString(QStringLiteral("DEEPSEEK_API_KEY"));
    if (provider.value(QStringLiteral("contextTokens")).toDouble(0) <= 0)
        provider[QStringLiteral("contextTokens")] = 131072;

    const bool diverged = oldProvider.value(QStringLiteral("baseURL")).toString() != url ||
                          oldProvider.value(QStringLiteral("model")).toString() != model ||
                          oldProvider.value(QStringLiteral("id")).toString() != id;
    QJsonObject root = existing;
    root[QStringLiteral("provider")] = provider;
    const QByteArray body = QJsonDocument(root).toJson(QJsonDocument::Indented);
    QDir().mkpath(Paths::gahHome());
    QSaveFile f(cfgPath);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(body);
        if (!f.commit())
            return; // 写盘失败不动侧车（旧档仍可用）
    } else {
        return;
    }

    if (!bootSnapshot && changed && diverged && m_gah &&
        m_gah->state() == QProcess::Running)
        hotRestartSidecar(); // 热重启：env 新 key + config.json 重载
    m_appliedKey = key;
    m_appliedUrl = url;
    m_appliedModel = model;
}

// 热重启（T-119）：与 shutdownSidecar 的差异 = 不撤设置页双槽（联动继续
// 在线）；杀树口径一致（mcp_server 随树收口）
void GahModule::hotRestartSidecar()
{
    qInfo("GahModule: 智能体页设置变更 → 侧车热重启（新 key/模型生效）");
    if (m_gah && m_gah->state() != QProcess::NotRunning) {
        const qint64 pid = m_gah->processId();
        m_gah->kill();
        m_gah->waitForFinished(3000);
        QProcess::execute(QStringLiteral("taskkill"),
                          {QStringLiteral("/PID"), QString::number(pid),
                           QStringLiteral("/T"), QStringLiteral("/F")});
    }
    ensureGah();
}

void GahModule::shutdownSidecar()
{
    if (m_services) {
        m_services->gahSetKeepAlive = nullptr;
        m_services->gahEngineStatus = nullptr;
        m_services->gahGatewayUrl = nullptr;
        m_services->gahOpenChat = nullptr;
    }
    if (m_gah && m_gah->state() != QProcess::NotRunning) {
        const qint64 pid = m_gah->processId();
        m_gah->kill();
        m_gah->waitForFinished(3000);
        QProcess::execute(QStringLiteral("taskkill"),
                          {QStringLiteral("/PID"), QString::number(pid),
                           QStringLiteral("/T"), QStringLiteral("/F")});
    }
    m_gatewayUrl.clear();
}

// ---- sidecar 拉起与保活看门狗 ----

// 在跑（自家子进程）则无事；不在则：孤儿（上一代 GoodyBox 崩溃遗留，pidfile
// 认领）收掉 → 下一拍重建；否则静默拉起（GAH_HOME 注入家目录，凭据经环境
// 变量注入、不落 GAH 盘——蓝图 §4）。父死子活同 DSH，退出路径才显式收口
void GahModule::ensureGah()
{
    if (m_shuttingDown)
        return; // 反装配闸（T-118）：补拉竞态——网关刚就绪即被二次收口拖死退出
    const QString root = gahSourceRoot();
    if (root.isEmpty()) {
        static bool warned = false; // 看门狗 60s 一拍，缺失告警只发一次
        if (!warned) {
            warned = true;
            qWarning("GahModule: GAH 源未找到（src/main.ts）——开发仓库检查 gah/ "
                     "或设 GOODYBOX_GAH_ROOT");
        }
        return;
    }

    if (m_gah && m_gah->state() != QProcess::NotRunning) {
        if (!m_gatewayUrl.isEmpty() && m_probeWakePending)
            sendProbeWake(); // 子进程活着但 URL 后到（理论少见）：补发探针
        return;
    }

    // 孤儿收口：GAH 家的 pidfile 指向存活进程而我们拿不到它的 stdout/token
    //（唤起链残缺）→ 精确收掉，下一拍重建（收口不净则下拍再试）。pidfile
    // 只由 GAH 自己写在本家目录，指错进程的风险仅限 pid 重用窗口
    const QString pidFile = Paths::gahHome() + QStringLiteral("/gah.pid");
    {
        QFile f(pidFile);
        if (f.open(QIODevice::ReadOnly)) {
            bool ok = false;
            const qint64 pid = f.readAll().trimmed().toLongLong(&ok);
            f.close();
            if (ok && pid > 0 && pid != QCoreApplication::applicationPid()
                && pidAlive(pid)) {
                qInfo("GahModule: 收掉孤儿 GAH（pid %lld），下拍重建", pid);
                QProcess::execute(QStringLiteral("taskkill"),
                                  {QStringLiteral("/PID"), QString::number(pid),
                                   QStringLiteral("/T"), QStringLiteral("/F")});
                return;
            }
        }
    }

    // 拉起（照 DshModule：CREATE_NO_WINDOW 防 node 黑窗；cwd=GAH 包根）
    if (!m_gah) {
        m_gah = new QProcess(this);
        m_gah->setProgram(gahNodeExe());
        connect(m_gah, &QProcess::readyReadStandardOutput, this, [this] {
            const QRegularExpressionMatch m = kGatewayUrlRegex.match(
                QString::fromUtf8(m_gah->readAllStandardOutput()));
            if (!m.hasMatch())
                return;
            m_gatewayUrl = m.captured(1);
            qInfo("GahModule: GAH 网关就绪 %s", qUtf8Printable(m_gatewayUrl));
            if (m_openWhenReady) {
                m_openWhenReady = false;
                QDesktopServices::openUrl(QUrl(m_gatewayUrl));
            }
            if (m_probeWakePending) {
                m_probeWakePending = false;
                sendProbeWake();
            }
        });
        connect(m_gah, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
            qWarning("GahModule: GAH sidecar 退出（code=%d）——看门狗下拍补拉", code);
            m_gatewayUrl.clear();
        });
    }
    m_gah->setArguments({ root + QStringLiteral("/src/main.ts") });
    m_gah->setWorkingDirectory(root);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("GAH_HOME"), Paths::gahHome());
    // MCP 域工具桥：goodybox_mcp_server.exe 与本 exe 同目录（打包位与开发
    // 树口径一致——build/Release 含该产物）；GAH 侧三级解析的权威来源
    const QString mcpServer = QCoreApplication::applicationDirPath()
                              + QStringLiteral("/goodybox_mcp_server.exe");
    if (QFileInfo::exists(mcpServer))
        env.insert(QStringLiteral("GAH_MCP_SERVER"), mcpServer);
    // 内置间隔覆盖文件路径（T-109 批3：自动化任务页写、AgentInboxModule 读，
    // 跨进程文件协议对齐 ExternalSyncWatcher dirty 先例）
    env.insert(QStringLiteral("GAH_OVERRIDES_FILE"),
               Paths::agentDataDir() + QStringLiteral("/builtin-overrides.json"));
    // 凭据注入（蓝图 §4：经环境变量，不落 GAH 盘）：M0 复用翻译 key，
    // 按预设环境名双注入（DEEPSEEK/GLM），provider 按 config.json 的
    // apiKeyEnv 取用；独立 key 设置随 M3 落地
    const QString apiKey = Settings::instance().apiKey(); // translate/apiKey
    if (!apiKey.isEmpty()) {
        env.insert(QStringLiteral("DEEPSEEK_API_KEY"), apiKey);
        env.insert(QStringLiteral("GLM_API_KEY"), apiKey);
    }
    m_gah->setProcessEnvironment(env);
    m_gatewayUrl.clear();
    m_gah->start();
    qInfo("GahModule: GAH 不在，侧车已后台拉起");
}

void GahModule::keepAlive()
{
    if (!Settings::instance().gahKeepAlive())
        return; // 总开关关停：看门狗已停表，此处双保险（DshModule 同口径）
    ensureGah();
}

// ---- 探针自检（M0 验收演示路径）----

// wake 一声：GAH durable 收件箱入队 → 排空循环消费（蓝图 M0 验收演示：
// 收件表塞事件 → GAH 醒来 → 调工具 → 回复可见）
void GahModule::sendProbeWake()
{
    const QUrl url(m_gatewayUrl);
    const QString token = QUrlQuery(url).queryItemValue(QStringLiteral("token"));
    if (url.port() <= 0 || token.isEmpty())
        return;
    if (!m_nam)
        m_nam = new QNetworkAccessManager(this);

    const QJsonObject body{
        {QStringLiteral("source"), QStringLiteral("probe")},
        {QStringLiteral("text"),
         QStringLiteral("探针自检：请用 fs 工具在工作区 notes/ 目录写 hello.md"
                        "（内容一句话：GAH M0 就绪），完成后用一句话向我确认。")},
    };
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1/wake").arg(url.port())));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader(QByteArrayLiteral("Authorization"),
                     "Bearer " + token.toUtf8());
    QNetworkReply *rep = m_nam->post(
        req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(rep, &QNetworkReply::finished, this, [this, rep] {
        rep->deleteLater();
        const QByteArray raw = rep->readAll();
        if (rep->error() != QNetworkReply::NoError) {
            qWarning("GahModule: 探针 wake 失败：%s", qUtf8Printable(rep->errorString()));
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        m_probeRunId = obj[QStringLiteral("id")].toString();
        if (m_probeRunId.isEmpty()) {
            qWarning("GahModule: 探针 wake 响应无 id：%s", qUtf8Printable(raw));
            return;
        }
        qInfo("GahModule: 探针事件已入箱 run=%s，开始轮询 feed",
              qUtf8Printable(m_probeRunId));
        startProbePolling();
    });
}

// 5s 一拍轮询 /feed（异步 QNAM，主线程零阻塞），找到本轮 run 的终结事件
// 即托盘气泡呈现（notify 槽现成）并停拍；约 90s 上限防悬挂
void GahModule::startProbePolling()
{
    m_probePollsLeft = 18;
    auto *pollTimer = new QTimer(this);
    pollTimer->setInterval(5000);
    connect(pollTimer, &QTimer::timeout, this, [this, pollTimer] {
        if (m_probePollsLeft <= 0) {
            qWarning("GahModule: 探针轮询超时（90s 无终结事件）");
            pollTimer->stop();
            pollTimer->deleteLater();
            return;
        }
        pollFeed();
        if (m_probePollsLeft <= 0) {
            pollTimer->stop();
            pollTimer->deleteLater();
        }
    });
    pollFeed(); // 首拍立即查（模型快则 2~3 拍内出结果）
    pollTimer->start();
}

void GahModule::pollFeed()
{
    if (m_probeRunId.isEmpty() || m_gatewayUrl.isEmpty() || !m_nam)
        return;
    const QUrl url(m_gatewayUrl);
    const QString token = QUrlQuery(url).queryItemValue(QStringLiteral("token"));
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1/feed?limit=50")
                                 .arg(url.port())));
    req.setRawHeader(QByteArrayLiteral("Authorization"), "Bearer " + token.toUtf8());
    QNetworkReply *rep = m_nam->get(req);
    connect(rep, &QNetworkReply::finished, this, [this, rep] {
        rep->deleteLater();
        if (rep->error() != QNetworkReply::NoError || m_probePollsLeft <= 0)
            return;
        m_probePollsLeft--;
        const QJsonArray events = QJsonDocument::fromJson(rep->readAll())
                                      .object()[QStringLiteral("events")]
                                      .toArray();
        QString finalReply;
        for (const auto &v : events) {
            const QJsonObject e = v.toObject();
            if (e[QStringLiteral("runId")].toString() != m_probeRunId)
                continue;
            const QString type = e[QStringLiteral("type")].toString();
            if (type == QStringLiteral("run-finished")) {
                finalReply = e[QStringLiteral("data")]
                                 .toObject()[QStringLiteral("reply")]
                                 .toString();
                break;
            }
            if (type == QStringLiteral("run-error")) {
                finalReply = QStringLiteral("（出错）")
                             + e[QStringLiteral("data")]
                                   .toObject()[QStringLiteral("error")]
                                   .toString();
                break;
            }
        }
        if (finalReply.isEmpty())
            return; // 本轮还没终结，等下一拍
        qInfo("GahModule: 探针 run 出结果：%s", qUtf8Printable(finalReply));
        if (m_services)
            m_services->notify(QStringLiteral("GAH 管家"), finalReply);
        m_probeRunId.clear();
        m_probePollsLeft = 0; // 停拍
    });
}


// 收件队列摘要（设置页状态行「接下来要干什么」）：读 GAH 家 inbox.json/
// tasks.json 小文件（KB 级）算 pending/排定/待确认——状态行 1s 轮询，此读
// 30s 缓存一次（红线 6：回调均值毫秒级）
QString GahModule::queueSummary()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!m_summaryCache.isNull() && now - m_summaryAtMs < 30000)
        return m_summaryCache;
    m_summaryAtMs = now;
    int pending = 0;
    int scheduled = 0;
    int review = 0;
    const QString home = Paths::gahHome();
    QFile inboxFile(home + QStringLiteral("/inbox.json"));
    if (inboxFile.open(QIODevice::ReadOnly)) {
        const QJsonArray events = QJsonDocument::fromJson(inboxFile.readAll())
                                      .object()[QStringLiteral("events")]
                                      .toArray();
        for (const auto &v : events) {
            const QJsonObject o = v.toObject();
            if (o[QStringLiteral("status")].toString() != QStringLiteral("pending"))
                continue;
            const qint64 deliverAt =
                static_cast<qint64>(o[QStringLiteral("deliverAtMs")].toDouble(0));
            if (deliverAt > now)
                scheduled++;
            else
                pending++;
        }
    }
    QFile tasksFile(home + QStringLiteral("/tasks.json"));
    if (tasksFile.open(QIODevice::ReadOnly)) {
        const QJsonArray tasks = QJsonDocument::fromJson(tasksFile.readAll())
                                     .object()[QStringLiteral("tasks")]
                                     .toArray();
        for (const auto &v : tasks) {
            if (v.toObject()[QStringLiteral("status")].toString()
                == QStringLiteral("review"))
                review++;
        }
    }
    m_summaryCache = QStringLiteral("队列 %1 · 排定 %2 · 待确认 %3")
                         .arg(pending)
                         .arg(scheduled)
                         .arg(review);
    return m_summaryCache;
}

// 工作摘要落盘监听（自 DshModule 移植）：GAH agent 在独立进程写
// digest/daily|monthly，无跨进程通知；QFileSystemWatcher 非递归监听叶子
// 目录，防抖 500ms 后广播 dshSummariesChanged（CalendarModule 刷新摘要）
void GahModule::ensureDigestWatcher()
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

} // namespace goodybox
