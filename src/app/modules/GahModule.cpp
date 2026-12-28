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
#include "ui/ThemeColors.h"         // uiColorSchemeDark（T-139 网页主题解析）
#include "ui/theming/FluentTheme.h" // fluentTheme（方向 accent 来源）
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
#include "core/agentharness/AgentHarness.h"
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

// pid 对应进程映像名是否 node.exe（孤儿收口第二道核验，批4）：pidfile 只含
// 数字，pid 重用窗口内可能指向无关进程——taskkill /T /F 是整树强杀，误杀
// 代价大，杀前必须验名。OpenProcess 失败（核验窗口内已退出）返回 false，
// 由调用方按「进程已死」处理，不杀
bool pidIsNode(qint64 pid)
{
#ifdef Q_OS_WIN
    const HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                   static_cast<DWORD>(pid));
    if (!h)
        return false;
    WCHAR path[1024] = {};
    DWORD size = 1024;
    const bool isNode =
        ::QueryFullProcessImageNameW(h, 0, path, &size)
        && QString::fromWCharArray(path, int(size))
               .endsWith(QStringLiteral("node.exe"), Qt::CaseInsensitive);
    ::CloseHandle(h);
    return isNode;
#else
    Q_UNUSED(pid);
    return false;
#endif
}

// 孤儿收口命令行核验（批4，第三道闸；只服务 pidfile 读出的陈旧 pid 的收口
// 决策——自家刚拉起的子进程管理路径（看门狗补拉/正常退出链）不走此处）：
// 映像名是 node.exe 仍不够——pid 重用窗口内可能恰是别的 node.exe（开发机上
// ZCode 本身就可能是 node），taskkill /T /F 是整树强杀。Get-CimInstance 取
// CommandLine（QProcess 启动，5s 超时预算；DSH 清场 PowerShell 先例同风格），
// 命中本机 GAH 源根的 src/main.ts 指纹才认自家——GAH 家路径走 GAH_HOME 环境
// 变量不在命令行里，源根+入口脚本才是命令行唯一稳定指纹。查询失败/超时/
// 空值一律 false 跳过不杀并留痕（保守口径：宁可不收，不误杀）
bool pidCommandLineIsGah(qint64 pid, const QString &gahRoot)
{
#ifdef Q_OS_WIN
    if (gahRoot.isEmpty())
        return false;
    QProcess proc;
    proc.start(QStringLiteral("powershell.exe"),
               {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"),
                QStringLiteral("-NoLogo"), QStringLiteral("-Command"),
                QStringLiteral("Get-CimInstance Win32_Process "
                               "-Filter 'ProcessId=%1' | Select-Object "
                               "-ExpandProperty CommandLine").arg(pid)});
    // 阻塞预算 2s（原 5s）：本函数在 GUI 线程同步执行，5s 会让首拍/看门狗
    // 一拍内的 UI 冻结上限过高。powershell -NoProfile 查 WMI 实测远低于 2s，
    // 超预算即判 false 跳过不杀（保守口径不变）。彻底异步化需重构孤儿收口
    // 决策链（涉及 m_shuttingDown 生命周期与时序），收益不抵风险，暂不做。
    if (!proc.waitForFinished(2000)) {
        if (proc.state() == QProcess::Running) { // 预算内未回：杀查询进程兜底
            proc.kill();
            proc.waitForFinished(1000);
        }
        return false;
    }
    if (proc.exitCode() != 0)
        return false;
    // 输出按系统码页解码（指纹路径 ASCII，编码无关判定）；斜杠统一——GAH
    // 拉起参数恒为正斜杠，历史孤儿命令行同源构造
    const QString cmdline =
        QString::fromLocal8Bit(proc.readAllStandardOutput())
            .replace(QLatin1Char('\\'), QLatin1Char('/'))
            .trimmed();
    if (cmdline.isEmpty())
        return false;
    const QString marker =
        QString(gahRoot).replace(QLatin1Char('\\'), QLatin1Char('/'))
        + QStringLiteral("/src/main.ts");
    return cmdline.contains(marker, Qt::CaseInsensitive);
#else
    Q_UNUSED(pid);
    Q_UNUSED(gahRoot);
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

    // DSH 退役清场（T-108 M3，一次性后台执行）：上一代遗留的 tools/dsh web
    // sidecar 收口（@deepseek-ai 标记认亲——我们的 GAH node 无此标记不误伤）。
    // 清场目标已绝迹（批4）：首轮扫描进程确认成功结束后写一次性完成标记
    //（dataRoot/dsh-sweep-done），此后启动见标记即跳过；扫描未确认成功或
    // 标记写入失败不写/不阻断（仅 qWarning，下次启动自然重扫）
    const QString dshSweepDoneMarker =
        Paths::dataRoot() + QStringLiteral("/dsh-sweep-done");
    if (dshSweepNeeded(QFileInfo::exists(dshSweepDoneMarker))) {
        QTimer::singleShot(5000, this, [this, dshSweepDoneMarker] {
            auto *sweep = new QProcess(this);
            connect(sweep, &QProcess::finished, this,
                    [sweep, dshSweepDoneMarker](int code, QProcess::ExitStatus st) {
                sweep->deleteLater();
                if (st != QProcess::NormalExit || code != 0)
                    return; // 未确认成功：不写标记，下次启动重扫（保守口径）
                QDir().mkpath(Paths::dataRoot());
                QSaveFile f(dshSweepDoneMarker);
                if (!f.open(QIODevice::WriteOnly) || !f.commit())
                    qWarning("GahModule: DSH 清场完成标记写入失败——下次启动重扫");
            });
            sweep->start(QStringLiteral("powershell.exe"),
                {QStringLiteral("-NoProfile"), QStringLiteral("-Command"),
                 QStringLiteral("Get-CimInstance Win32_Process -Filter \"Name='node.exe'\" | "
                                "Where-Object { $_.CommandLine -like '*@deepseek-ai*' } | "
                                "ForEach-Object { Stop-Process -Id $_.ProcessId -Force }")});
        });
    }

    // Ctrl+G 唤起智能体网页（T-087 热键保留，T-108 M3 语义切 GAH；键位沿用 dsh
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

    // T-120：模型 API 的唯一编辑口移驻网页「智能体设置」（config.json provider
    // 节为真源，侧车内热生效），本模块退役 T-119 的 INI→config 联动与热重启；
    // 旧 INI 键在首启做一次性迁移（config 缺 key 而 INI 有 → 迁入）
    migrateProviderFromIni();

    // T-139：GAH 网页主题跟随应用（颜色模式浅/深 + 方向 accent）——落
    // ui-theme.json，gateway /ui/theme 供网页取；设置变更即重写（网页刷新生效）
    writeUiThemeFile();
    connect(&services, &AppServices::settingsChanged, this,
            [this] { writeUiThemeFile(); });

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
                       ? QStringLiteral("未运行 · 等待看门狗拉起")
                       : QStringLiteral("已停用");
        }
        const QString summary = queueSummary();
        return summary.isEmpty() ? base : base + QStringLiteral(" · ") + summary;
    };
    // 网关地址槽（收件表模块投递 /wake 用；空串=侧车不在或未握手）
    services.gahGatewayUrl = [this]() -> QString { return m_gatewayUrl; };
    // 网页唤起（设置页对话入口卡）：URL 已知直接开浏览器；未知先拉起、
    // 捕获行就绪后补开（DshModule openChat 同型）
    services.gahOpenChat = [this] {
        m_openWhenReady = true;
        ensureGah();
        if (!m_gatewayUrl.isEmpty()) {
            m_openWhenReady = false;
            QDesktopServices::openUrl(QUrl(m_gatewayUrl));
        }
    };
    // 网页栏目直达（T-120：原生设置「智能体设置」跳转卡 → 网页智能体设置页）
    services.gahOpenView = [this](const QString &view) {
        m_pendingView = view;
        ensureGah();
        if (!m_gatewayUrl.isEmpty()) {
            openGatewayView(m_pendingView);
            m_pendingView.clear();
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
    // 槽撤销必须先于收口与模块析构（R5-08）：槽 lambda 捕获 this、本体存在
    // AppServices（活得比本模块久），反装配后若不撤，设置页 1s 轮询照旧调用
    // 即悬垂 UAF——此处先撤槽，此后任何槽调用都被 SettingsDialog 的判空守卫
    // 拦下；m_keepAliveTimer 已先行置 nullptr，gahSetKeepAlive 内的
    // `if (!m_keepAliveTimer) return;` 悬垂防护保持双保险语义
    revokeSlots();
    shutdownSidecar();
}

// INI 旧 API 键一次性迁移（T-120）：模型 API 编辑口移驻网页后，config.json
// provider 节成为唯一真源。仅当 config 缺 apiKey 且 INI translate/apiKey 有值
// 时迁入（key/baseURL/model + id 按 baseURL 逐商映射 + apiKeyEnv/contextTokens
// 兜底）——老用户升级首启自动搬家，之后 INI 键成只读遗档不再写
// GAH 网页主题（T-139）：颜色模式浅/深 + 当前方向 accent 写 GAH 家
// ui-theme.json；gateway /ui/theme 原样回给网页（网页据此切 CSS 主题块）。
// accentSoft 是 #AARRGGBB（Fluent 口径），转 rgba() 直接可用
void GahModule::writeUiThemeFile()
{
    const bool dark = uiColorSchemeDark();
    const FluentTokens t = fluentTheme(dark);
    const QColor soft(QString::fromLatin1(t.accentSoft));
    const QString softRgba = QStringLiteral("rgba(%1,%2,%3,%4)")
                                 .arg(soft.red())
                                 .arg(soft.green())
                                 .arg(soft.blue())
                                 .arg(QString::number(soft.alphaF(), 'f', 2));
    const QJsonObject o{
        {QStringLiteral("mode"), dark ? QStringLiteral("dark") : QStringLiteral("light")},
        {QStringLiteral("accent"), QString::fromLatin1(t.accent)},
        {QStringLiteral("accentHover"), QString::fromLatin1(t.accentHover)},
        {QStringLiteral("accentSoft"), softRgba},
        {QStringLiteral("accentStrong"), QString::fromLatin1(t.accentPressed)},
        {QStringLiteral("accentStrongHover"), QString::fromLatin1(t.accentHover)},
        {QStringLiteral("onAccent"), QString::fromLatin1(t.onAccent)},
        // T-147：中性色族全量注入（T-139 只注 accent 系，网页底/卡/文本一直
        // 是 Fluent 冷灰写死——四方向暖/冷底与网页分裂，用户报「颜色不对」）。
        // 网页启动注入覆盖 --bg/--panel/--line/--divider/--fg/--dim/--dim2/
        // --hover/--ctrl/--ctrl-border/--subtle，未注入字段回退
        // CSS 写死值（旧网页向后兼容）
        {QStringLiteral("bg"), QString::fromLatin1(t.bgBase)},
        {QStringLiteral("panel"), QString::fromLatin1(t.bgCard)},
        {QStringLiteral("panelHover"), QString::fromLatin1(t.bgCardHover)},
        {QStringLiteral("subtle"), QString::fromLatin1(t.bgSubtle)},
        {QStringLiteral("line"), QString::fromLatin1(t.cardStroke)},
        {QStringLiteral("divider"), QString::fromLatin1(t.divider)},
        {QStringLiteral("fg"), QString::fromLatin1(t.textPrimary)},
        {QStringLiteral("dim"), QString::fromLatin1(t.textSecondary)},
        {QStringLiteral("dim2"), QString::fromLatin1(t.textTertiary)},
        {QStringLiteral("hover"), QString::fromLatin1(t.ctrlHover)},
        {QStringLiteral("ctrl"), QString::fromLatin1(t.ctrlBg)},
        {QStringLiteral("ctrlBorder"), QString::fromLatin1(t.ctrlBorder)},
        {QStringLiteral("err"), QString::fromLatin1(t.errText)},
        {QStringLiteral("ok"), QString::fromLatin1(t.successText)},
    };
    QDir().mkpath(Paths::gahHome());
    // QSaveFile 原子替换（同 migrateProviderFromIni 先例）：侧车网页进程会读
    // ui-theme.json，裸写存在半截 JSON 的读窗口，撞读即主题坏档
    QSaveFile f(Paths::gahHome() + QStringLiteral("/ui-theme.json"));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

void GahModule::migrateProviderFromIni()
{
    const QString cfgPath = Paths::gahHome() + QStringLiteral("/config.json");
    bool cfgBad = false; // config.json 存在但坏档（解析失败/根非 object）
    QJsonObject root;
    {
        QFile f(cfgPath);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray raw = f.readAll();
            // 坏档判定口径与 agentharness::loadInboxDocument 一致（批B验收补充）：
            // 解析失败或根非 object 为坏；合法空对象 {} 与空数组 [] 不算坏
            QJsonParseError parseError;
            const QJsonDocument parsed = QJsonDocument::fromJson(raw, &parseError);
            const bool legalEmptyArray = parsed.isArray() && parsed.array().isEmpty();
            cfgBad = parseError.error != QJsonParseError::NoError
                     || (!parsed.isObject() && !legalEmptyArray);
            root = parsed.object();
        }
    }
    QJsonObject provider = root.value(QStringLiteral("provider")).toObject();
    if (!provider.value(QStringLiteral("apiKey")).toString().isEmpty())
        return; // 已有新档（网页已配置/已迁移）——绝不清用户的网页配置

    Settings &st = Settings::instance();
    const QString key = st.apiKeyRaw();
    if (key.isEmpty())
        return; // INI 也没有：全新安装，网页里现配
    QString url = st.apiBaseUrlRaw();
    QString model = st.apiModelRaw();
    if (url.isEmpty())
        url = QStringLiteral("https://api.deepseek.com/v1");
    if (model.isEmpty())
        model = QStringLiteral("deepseek-chat");

    // id 按 baseURL 逐商映射（与网页 providerSet / T-119 同规则）
    QString id = provider.value(QStringLiteral("id")).toString(QStringLiteral("deepseek"));
    const QString host = url.toLower();
    if (host.contains(QStringLiteral("bigmodel")))
        id = QStringLiteral("glm");
    else if (host.contains(QStringLiteral("deepseek")))
        id = QStringLiteral("deepseek");
    else if (host.contains(QStringLiteral("openai.com")))
        id = QStringLiteral("openai");

    provider[QStringLiteral("id")] = id;
    provider[QStringLiteral("baseURL")] = url;
    provider[QStringLiteral("model")] = model;
    provider[QStringLiteral("apiKey")] = key;
    if (provider.value(QStringLiteral("apiKeyEnv")).toString().isEmpty())
        provider[QStringLiteral("apiKeyEnv")] = QStringLiteral("DEEPSEEK_API_KEY");
    if (provider.value(QStringLiteral("contextTokens")).toDouble(0) <= 0)
        provider[QStringLiteral("contextTokens")] = 131072;
    root[QStringLiteral("provider")] = provider;
    // 坏档留证（批B验收补充，.bad 纪律）：走到这里即将用新档覆写 config.json，此前坏档（可能
    // 含用户手改配置）无证丢失——与批 B TS 侧 loadConfig 的 .bad 口径对齐、
    // 判定同 loadInboxDocument。置此而非迁移入口：INI 无 key 的早退分支必须
    // 维持「不动任何文件」现状。先删旧证再改名（只留最近一份证），改名失败
    // 不阻塞迁移——原档原地保留，将被覆写（与 loadInboxDocument 同取舍）
    if (cfgBad) {
        const QString bad = cfgPath + QStringLiteral(".bad");
        QFile::remove(bad);
        QFile::rename(cfgPath, bad);
    }
    QDir().mkpath(Paths::gahHome());
    QSaveFile f(cfgPath);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        if (f.commit())
            qInfo("GahModule: INI 旧 API 键已迁入 GAH config.json（网页智能体设置为唯一编辑口）");
    }
}

// 网页栏目直达（T-120）：网关 URL 追加 &view=<栏目>（index.html 按 query
// 参数切视图）；URL 未就绪时由捕获回调补开（m_pendingView）
void GahModule::openGatewayView(const QString &view)
{
    if (m_gatewayUrl.isEmpty())
        return;
    QUrl url(m_gatewayUrl);
    QUrlQuery query(url);
    query.addQueryItem(QStringLiteral("view"), view);
    url.setQuery(query);
    QDesktopServices::openUrl(url);
}

// 连带收口自家 sidecar：JSONL 追加式存储强杀安全（对齐 DSH 口径）。退出
// 路径与总开关关停共用；**/T 杀进程树**——node 的子进程 mcp_server 随树
// 收口（架构核对 2026-12-02：QProcess::kill 只杀 node 本体，mcp_server 会
// 成孤儿）。退出后无看门狗，不会有机制复活 GAH。
// R5-08：槽撤销已拆至 revokeSlots（仅 shutdown 反装配路径调用），开关关停
// 不再撤销槽位——否则「关→再开」后 SettingsDialog 判空守卫直接跳过
// gahSetKeepAlive(true)，看门狗不重启、侧车不拉起，状态行与对话入口卡死
// 到重启 GoodyBox
void GahModule::shutdownSidecar()
{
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

// 撤销五个 AppServices 槽（总开关/状态行/网关地址/对话入口/栏目直达），
// 只在模块 shutdown() 反装配路径调用（R5-08 自 shutdownSidecar 拆出）：
// 槽 lambda 捕获 this 而本体在 AppServices（随应用壳存活），模块析构后不撤
// 即悬垂；反装配先撤槽再析构成员，后续槽调用一律被调用方判空守卫拦下。
// 总开关「关」路径只收口进程不撤槽，槽位原样保留供「再开」直接复用
void GahModule::revokeSlots()
{
    if (!m_services)
        return;
    m_services->gahSetKeepAlive = nullptr;
    m_services->gahEngineStatus = nullptr;
    m_services->gahGatewayUrl = nullptr;
    m_services->gahOpenChat = nullptr;
    m_services->gahOpenView = nullptr;
}

// ---- sidecar 拉起与保活看门狗 ----

// 在跑（自家子进程）则无事；不在则：孤儿（上一代 GoodyBox 崩溃遗留，pidfile
// 认领）收掉 → 下一拍重建；否则静默拉起（GAH_HOME 注入家目录）。
// 凭据口径（T-120 修订，取代蓝图 §4「凭据不落 GAH 盘」的旧表述）：config.json
// 的 provider 节自 T-120 起是 API key 的唯一编辑口（网页「智能体设置」可改），
// 因此 key 以明文存于 %LOCALAPPDATA%\GoodyBox\gah\config.json；该目录默认 ACL
// 为当前用户 + Administrators，普通用户不可读。运行期仍经 apiKeyEnv 指向的
// 环境变量注入侧车（见 migrateProviderFromIni），config.json 是持久化来源。
// 安全前提：不要随手把该文件或其所在目录分享/提交/打包给他人。
// 父死子活同 DSH，退出路径才显式收口
// goodybox-cli 技能文档种子（T-138，仅缺才建）：GAH 技能面让 agent 随时
// 可查 CLI 用法；运行路径经 GOODYBOX_CLI 环境变量（ensureGah 注入），本文
// 档只教调用形态与语义要点，不硬编码绝对路径。用户可改写技能页内容
void GahModule::seedCliSkillDoc()
{
    const QString dir = Paths::gahHome() + QStringLiteral("/skills/goodybox-cli");
    const QString file = dir + QStringLiteral("/SKILL.md");
    QDir().mkpath(dir);
    // v2 升级（T-147）：v1 种子是 bash 口径（$VAR + 单引号包 JSON），Windows
    // shell 工具实际跑 cmd /c——单引号是字面字符、多层转义会把 JSON 弄坏，
    // 自动化任务曾空转烧满回合上限报 LoopError。旧种子（无 v2 标记）升级覆盖；
    // 用户改写过且无标记的极小概率损失可接受（本文档是工具说明书）
    QFile existing(file);
    QString old;
    if (existing.open(QIODevice::ReadOnly)) {
        old = QString::fromUtf8(existing.readAll());
        existing.close();
        if (old.contains(QLatin1String("seed-v2")))
            return; // v2 已就位（含用户改写后保留标记的情况）
    }
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    f.write(QStringLiteral(
                "<!-- seed-v2 -->\n"
                "# goodybox-cli —— 内置域接口命令行\n\n"
                "> 由 GoodyBox 预置（v2，Windows cmd 口径）；运行路径在环境变量\n"
                "> GOODYBOX_CLI。shell 工具在 Windows 实际执行 cmd /c。\n\n"
                "## 调用形态（cmd 口径，务必照抄引号写法）\n\n"
                "```bat\n"
                "rem 无参数\n"
                "\"%GOODYBOX_CLI%\" goodybox_todo_list\n"
                "rem 带参数：--json 后的 JSON 用双引号包裹，内部字符串引号用 \\\" 一层转义\n"
                "\"%GOODYBOX_CLI%\" goodybox_todo_add --json \"{\\\"date\\\":\\\"2026-12-12\\\",\\\"title\\\":\\\"买牛奶\\\"}\"\n"
                "rem 全部工具+参数说明\n"
                "\"%GOODYBOX_CLI%\" tools\n"
                "```\n\n"
                "## 转义铁律（违反即任务失败）\n\n"
                "- **不要用单引号**包 JSON——cmd 不认单引号，会原样传给程序导致解析失败。\n"
                "- **不要多层转义**——JSON 内部引号只需 `\\\"` 一层；`\\\\\\\"` 这类多层\n"
                "  反斜杠会让参数变成非法 JSON。\n"
                "- **不要用 bash 语法**（$VAR、| 管道接 jq 等）——本环境是 cmd。\n"
                "- 环境变量用 `%GOODYBOX_CLI%` 写法（cmd 会展开）。\n\n"
                "## 要点\n\n"
                "- 写类操作（todo_add/todo_edit/todo_complete/todo_delete 等）直接生效：\n"
                "  桌面日历实时刷新，无确认弹窗；动手前想清楚，依据写进回复。\n"
                "- 勾选/取消完成用 todo_complete（done 传 true/false 均有效）。\n"
                "- 跨日改期：todo_edit 传 new_date（原 date 定位条目当前所在日期）。\n"
                "- 防幻觉铁律：任何写操作之后必须再跑 todo_list 复核，回复引用条目 id。\n"
                "- 删除从严：只删作废/错录条目，先列将删项与依据；判断已做完优先标记完成。\n"
                "- 某工具调用被拒（已在设置「内部工具」停用）时，换替代工具或向用户说明。\n"
                "- **回合预算**：任务上限 32 回合。多步任务先在心里列步骤再动手，\n"
                "  不要反复试错空转；连续失败 2 次就换思路或如实向用户说明。\n")
                .toUtf8());
    f.close();
}

void GahModule::ensureGah()
{
    if (m_shuttingDown)
        return; // 反装配闸（T-118）：补拉竞态——网关刚就绪即被二次收口拖死退出
    seedCliSkillDoc(); // T-138：goodybox-cli 技能文档（仅缺才建）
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
                // 杀前双核验（批4）：pid 重用窗口内 pidfile 可能指向无关进程，
                // taskkill /T /F 是整树强杀，宁可不收不可误杀——第一道验映像
                // 名 node.exe，第二道验命令行指纹（本机 GAH 源根 src/main.ts）
                if (!pidIsNode(pid)) {
                    qWarning("GahModule: pidfile pid %lld 已退出或映像名非 "
                             "node.exe（疑 pid 重用），跳过孤儿收口",
                             pid);
                } else if (!pidCommandLineIsGah(pid, root)) {
                    qWarning("GahModule: pidfile pid %lld 命令行非本机 GAH 源根"
                             "（node.exe 重用/查询失败），跳过孤儿收口",
                             pid);
                } else {
                    qInfo("GahModule: 收掉孤儿 GAH（pid %lld），下拍重建", pid);
                    QProcess::execute(QStringLiteral("taskkill"),
                                      {QStringLiteral("/PID"), QString::number(pid),
                                       QStringLiteral("/T"), QStringLiteral("/F")});
                    return;
                }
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
            if (!m_pendingView.isEmpty()) {
                openGatewayView(m_pendingView);
                m_pendingView.clear();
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
    // 内置域接口命令行（T-138 路线裁决：MCP 九模块退役，AI 经 shell 直调
    // goodybox-cli.exe——同目录产物；GOODYBOX_CLI 供技能文档与提示词引用）
    const QString cliPath =
        QCoreApplication::applicationDirPath() + QStringLiteral("/goodybox-cli.exe");
    if (QFileInfo::exists(cliPath))
        env.insert(QStringLiteral("GOODYBOX_CLI"), cliPath);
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


// 收件队列摘要（设置页状态行「接下来要干什么」）：读桌面收件表
// agentDataDir/inbox.json（O-1 修正：原读 GAH 家 inbox.json 不存在——该处由
// TS 侧 WakeInbox 落 wake.jsonl；桌面档的写入方是 AgentInboxModule）与 GAH 家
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
    // 解析容错与计数全数委托 agentharness 单一实现（queueCounts/countReview
    // 纯函数，可单测；排定 = nextAttemptMs>now 的未到期条目；坏 JSON 空
    // 返回 0——两函数容错分支均与原内联实现逐分支等价，R5-05 收编）
    QFile inboxFile(Paths::agentDataDir() + QStringLiteral("/inbox.json"));
    if (inboxFile.open(QIODevice::ReadOnly)) {
        const agentharness::AgentQueueCounts counts = agentharness::queueCounts(
            agentharness::InboxDocument::fromJson(inboxFile.readAll()), now);
        pending = counts.queued;
        scheduled = counts.scheduled;
    }
    QFile tasksFile(Paths::gahHome() + QStringLiteral("/tasks.json"));
    if (tasksFile.open(QIODevice::ReadOnly))
        review = agentharness::countReview(
            QJsonDocument::fromJson(tasksFile.readAll()).object());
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
