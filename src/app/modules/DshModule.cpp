#include "DshModule.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileSystemWatcher>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QProcess>
#include <QRegularExpression>
#include <QUuid>
#include <QStandardPaths>
#include <QTimer>

#include "../AppServices.h"
#include "core/calendar/CalendarSettings.h"
#include "core/hotkey/GlobalHotKey.h"
#include "core/settings/Settings.h"
#include "ui/dsh/DshBallLogic.h"
#include "ui/dsh/DshFloatingBall.h"
#include "ui/dsh/DshSetupWizard.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace poptools {

namespace {

// 数据目录口径唯一（QStandardPaths::AppLocalDataLocation 进程内恒定）
QString dataRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
}

QString dshDir()
{
    return dataRoot() + QStringLiteral("/dsh");
}

// dsh 官方桌面端（T-078）：Electron 应用自带 host/更新/账号，主界面即它本体。
// electron-builder NSIS 默认 per-user 安装位；未安装返回空（openChat 进安装向导）
QString dshDesktopExe()
{
    return dshDesktopExePath(
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
}

// 桌面端 host 家（shared profile runner 无 DSH_HOME 注入时用默认 ~/.dsh）
QString desktopHome()
{
    return QDir::home().filePath(QStringLiteral(".dsh"));
}

QString desktopPatchPath()
{
    return desktopHome() + QStringLiteral("/profiles/desktop/cordis.patch.yml");
}

// MCP patch 的 mcp-manager 条目文本（command 随当前 exe 形态生成）。
// 全新写入与追加两条路径共用本函数，生成文本必须逐字符一致（批 6 去重）
QString mcpPatchEntry(const QString &exePath)
{
    return QStringLiteral("- id: mcp-manager\n  config:\n    servers:\n"
                          "      poptools:\n        transport: stdio\n"
                          "        command: \"%1\"\n        args: []\n"
                          "        env: {}\n        cwd: \"\"\n        url: \"\"\n"
                          "        headers: {}\n        enabled: true\n"
                          "        startupTimeoutMs: 60000\n"
                          "        toolLoading: eager\n")
        .arg(exePath);
}

// 内置管家人格基线（T-083：T-074 原文随 dsh-home 清理丢失，按其精神重写）。
// 落在官方用户全局链根 ~/.dsh/AGENTS.md（agent-instructions 对 ~/.dsh 与
// ~/.agents 两个全局根等价去重），任何工作区开会话都会注入；存在不覆盖
// 内置管家人格基线（T-083）。落在官方用户全局链根 ~/.dsh/AGENTS.md；
// 含「由 PopTools 维护」标记 = 托管文件，模板升级时随版本刷新；用户手工
// 改过（无标记）则存在不覆盖
const QString kAgentsBaseline = QStringLiteral(
    "# DeepSeek Harness 管家基线（由 PopTools 维护：托管文件随 PopTools 升级"
    "刷新；要手工修改请先删除本行标记）\n"
    "\n"
    "你是 DeepSeek Harness 管家，运行在用户的 Windows 桌面上，经 PopTools 的\n"
    "MCP 工具集（poptools）感知与操作本机。\n"
    "\n"
    "## 能力与数据约定\n"
    "- 活动数据：活动监控开启时，键入文本、窗口时间线、剪贴板流按天存本地，\n"
    "  用 poptools_activity_daily 按需查询；密码与高熵敏感串已打码。\n"
    "- 日报/月报：归纳「本日工作记录/月报」时，先取活动数据，再经\n"
    "  poptools_write_daily_digest / poptools_write_monthly_digest 写入约定\n"
    "  路径——日：dsh/daily/YYYY-MM-DD.md，月：dsh/monthly/YYYY-MM.md\n"
    "  （桌面日历按此约定显示「有记录」标识与摘要入口）。\n"
    "- 其余桌面工具：日历日程、桌面收纳盒、截图历史（近 30 天 OCR 标注）、\n"
    "  翻译、PopTools 设置读写，均有同名域工具，优先用工具取证再回答。\n"
    "\n"
    "## 纪律\n"
    "- 日报/月报每天（月）只有一个文件：再次归纳必须更新原文件（保留原有\n"
    "  条目、增量修订），禁止改名或另存副本；文件不存在才新建。\n"
    "- 所有数据只存本机；引用活动数据时做本地汇总，不向外发送原文。\n"
    "- 工具失败如实说明，不编造数据；日报只写有证据的条目。\n"
    "- 用简体中文，简洁直接，先结论后细节。\n");

// 桌面端是否在跑：进程名快照（tlhelp32，毫秒级一次性，init/唤起路径各一次；
// 与 UIA/Win32 窗口树枚举不同类，不构成主线程红线问题）
bool dshDesktopRunning()
{
#ifdef Q_OS_WIN
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W entry;
    entry.dwSize = sizeof(entry);
    bool running = false;
    if (Process32FirstW(snap, &entry)) {
        do {
            if (QString::fromWCharArray(entry.szExeFile).compare(
                    QStringLiteral("DeepSeek Harness.exe"), Qt::CaseInsensitive) == 0) {
                running = true;
                break;
            }
        } while (Process32NextW(snap, &entry));
    }
    CloseHandle(snap);
    return running;
#else
    return false;
#endif
}

// 官方工作区注册表（storage domain workspace v2）。PopTools 直接启动桌面端、
// 无 DSH_HOME 注入，家恒为默认 ~/.dsh（P-073 口径：只认产品实际家）
QString workspaceRegistryPath()
{
    return QDir::home().filePath(QStringLiteral(".dsh/storages/workspace.json"));
}

// ---- 默认工作区预置（T-083 用户拍板：工作区目录放日历记录下） ----
// 官方桌面端在注册表为空时弹「选择工作区」（首用自动建默认的逻辑会被
// 旧会话残留挡住，见 navigation.ts restoreSelection）；注册表里有工作区
// 则启动即自动连上开空白会话。此处预置一条，注册表已有任何工作区则不动。
// 桌面端运行中跳过（其内存注册表随后落盘会覆盖本次改写），下次再种；
// 种过一次即留标记，用户日后手动删除不复活。
void ensureDefaultWorkspaceRegistered()
{
    const QString marker = dataRoot() + QStringLiteral("/dsh/dsh-workspace.seeded");
    if (QFileInfo::exists(marker))
        return;
    const QString wsDir = CalendarSettings::dataDir() + QStringLiteral("/dsh-workspace");
    QDir().mkpath(wsDir);
    const QString canon = QDir(wsDir).canonicalPath();
    if (canon.isEmpty() || dshDesktopRunning())
        return;

    const QString registryPath = workspaceRegistryPath();
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    QJsonObject rootObj;
    QFile f(registryPath);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        rootObj = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        const QJsonObject global = rootObj.value(QLatin1String("global")).toObject();
        const QJsonObject workspaces =
            rootObj.value(QLatin1String("tables")).toObject()
                .value(QLatin1String("workspaces")).toObject();
        // 只种空注册表：用户已建过（或有记录）一律不动；坏档交给官方自愈
        if (!global.value(QLatin1String("initialized")).toBool()
            || !global.value(QLatin1String("workspaceIds")).toArray().isEmpty()
            || !workspaces.isEmpty())
            return;
    } else {
        // 首次运行前预创建：与官方自举产物同构（unit 头 + 空全局 + 空表）
        rootObj = QJsonObject{
            {QLatin1String("unit"),
             QJsonObject{{QLatin1String("name"), QStringLiteral("workspace")},
                          {QLatin1String("version"), 2}}},
            {QLatin1String("global"),
             QJsonObject{{QLatin1String("initialized"), true},
                          {QLatin1String("workspaceIds"), QJsonArray{}},
                          {QLatin1String("archivedSessionIds"), QJsonArray{}},
                          {QLatin1String("pinnedSessionIds"), QJsonArray{}}}},
            {QLatin1String("tables"),
             QJsonObject{{QLatin1String("workspaces"), QJsonObject{}}}}};
    }

    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QJsonObject global = rootObj.value(QLatin1String("global")).toObject();
    QJsonArray ids = global.value(QLatin1String("workspaceIds")).toArray();
    ids.append(id);
    global.insert(QLatin1String("workspaceIds"), ids);
    QJsonObject tables = rootObj.value(QLatin1String("tables")).toObject();
    QJsonObject workspaces = tables.value(QLatin1String("workspaces")).toObject();
    // workspaceRecord（spec.ts）：path 为 fs.realpath 规范路径，时间戳 ISO-8601
    workspaces.insert(id, QJsonObject{
                              {QLatin1String("path"), QDir::toNativeSeparators(canon)},
                              {QLatin1String("title"), QStringLiteral("PopTools 默认工作区")},
                              {QLatin1String("sessionIds"), QJsonArray{}},
                              {QLatin1String("createdAt"), now},
                              {QLatin1String("updatedAt"), now}});
    tables.insert(QLatin1String("workspaces"), workspaces);
    rootObj.insert(QLatin1String("global"), global);
    rootObj.insert(QLatin1String("tables"), tables);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(rootObj).toJson(QJsonDocument::Compact));
        QFile markerFile(marker);
        if (markerFile.open(QIODevice::WriteOnly))
            markerFile.close();
        qInfo("DshModule: 默认工作区已预置 %s", qUtf8Printable(canon));
    }
}

// ---- 日报定时归纳预置（T-083 用户拍板：cron 定时刷新 + 单文件日报） ----
// 官方调度子系统（schedule domain v2，storages/schedule.json）：cron 五字段
// + 显式时区，到期投递为会话内普通消息，agent 经 MCP 工具写日报（用户可在
// 桌面端「自动化任务」页查看/改期/暂停）。仅在任务表为空时预置一条——
// 用户已有任务、或删过本任务（标记在）则跟随用户；桌面端运行中跳过
//（同工作区预置的理由）
void ensureDailyDigestScheduleRegistered()
{
    const QString marker = dataRoot() + QStringLiteral("/dsh/dsh-schedule.seeded");
    if (QFileInfo::exists(marker) || dshDesktopRunning())
        return;
    const QString path = QDir::home().filePath(QStringLiteral(".dsh/storages/schedule.json"));
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    QJsonObject rootObj;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        rootObj = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        // 单位头不在（坏档/异构）→ 不动，交官方自愈
        if (!rootObj.value(QLatin1String("unit")).toObject()
                 .value(QLatin1String("name")).toString().isEmpty())
            return;
    } else {
        rootObj = QJsonObject{
            {QLatin1String("unit"),
             QJsonObject{{QLatin1String("name"), QStringLiteral("schedule")},
                          {QLatin1String("version"), 2}}},
            {QLatin1String("global"), QJsonValue()},
            {QLatin1String("tables"),
             QJsonObject{{QLatin1String("tasks"), QJsonObject{}}}}};
    }
    QJsonObject tables = rootObj.value(QLatin1String("tables")).toObject();
    QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
    if (!tasks.isEmpty())
        return; // 用户已有定时任务：跟随用户

    // scheduledAt = 下一次触发点（cron 整点 9–21，本机即 Asia/Shanghai）：
    // 当前整点 +1h，越出窗口则次日 9 点
    QDateTime next = QDateTime::currentDateTime();
    next.setTime(QTime(next.time().hour(), 0, 0, 0));
    next = next.addSecs(3600);
    if (next.time().hour() < 9 || next.time().hour() > 21) {
        next = next.addDays(1);
        next.setTime(QTime(9, 0, 0, 0));
    }
    const QString prompt = QStringLiteral(
        "这是 PopTools 预置的定时归纳任务，供桌面日历展示今日摘要。请：\n"
        "1) 调 poptools_activity_daily 取今天（当地时间）的活动数据；\n"
        "2) 调 poptools_read_daily_digest 读今天已有的日报（如有）；\n"
        "3) 合并归纳后调 poptools_write_daily_digest 写回今天日期的日报。\n"
        "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、\n"
        "增量修订），不存在才新建；禁止改名或另存副本。完成后用一句话说明\n"
        "本次增量即可，不要提问。");
    tasks.insert(QStringLiteral("poptools-daily-digest"), QJsonObject{
        {QLatin1String("record"),
         QJsonObject{{QLatin1String("id"), QStringLiteral("poptools-daily-digest")},
                      {QLatin1String("kind"), QStringLiteral("cron")},
                      {QLatin1String("title"), QStringLiteral("PopTools 日报定时归纳")},
                      {QLatin1String("prompt"), prompt},
                      {QLatin1String("expression"), QStringLiteral("0 9-21 * * *")},
                      {QLatin1String("timeZone"), QStringLiteral("Asia/Shanghai")},
                      {QLatin1String("scheduledAt"),
                       next.toUTC().toString(QStringLiteral("yyyy-MM-dd'T'hh:mm:ss.zzzZ"))}}},
        {QLatin1String("target"), QJsonObject{{QLatin1String("kind"), QStringLiteral("new_once")}}},
        {QLatin1String("status"), QStringLiteral("active")},
        {QLatin1String("involvedSessionIds"), QJsonArray{}},
        {QLatin1String("createdAt"), now},
        {QLatin1String("updatedAt"), now},
        {QLatin1String("deliveryHistory"),
         QJsonObject{{QLatin1String("records"), QJsonArray{}},
                      {QLatin1String("earlierRecordsUnavailable"), false},
                      {QLatin1String("earlierRecordsPruned"), false}}}});
    tables.insert(QLatin1String("tasks"), tasks);
    rootObj.insert(QLatin1String("tables"), tables);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(rootObj).toJson(QJsonDocument::Compact));
        QFile markerFile(marker);
        if (markerFile.open(QIODevice::WriteOnly))
            markerFile.close();
        qInfo("DshModule: 日报定时归纳任务已预置（cron 0 9-21 * * *）");
    }
}

} // namespace

// 仅作 QObject 接线中枢；子对象经父子关系随模块析构
DshModule::DshModule(QObject *parent)
    : QObject(parent)
{
}

void DshModule::init(AppServices &services)
{
    m_services = &services;

    // 呼出热键（注册失败由组合根统一气泡告知）
    const quint32 hkVk = Settings::instance().dshHotKeyVk();
    const quint32 hkMods = Settings::instance().dshHotKeyModifiers();
    services.registerHotKey(hkVk, hkMods, [this] {
        // 热键回调在 GlobalHotKey 原生事件过滤器栈中直发——GUI 操作延迟到
        // 事件循环（PinModule/CaptureModule singleShot 先例）
        QTimer::singleShot(0, QCoreApplication::instance(), [this] { openChat(); });
    });

    services.dshOpenChat = [this] { openChat(); };

    // T-067：工作摘要查询槽（桌面日历消费）——路径即存在性，内容由消费方读。
    // 文件约定路径 dsh/daily|monthly/，M2 起 dsh 定时任务经 MCP 桥写入续命
    services.dshDailyDigestPath = [](int y, int m, int d) {
        const QDate date(y, m, d);
        if (!date.isValid())
            return QString();
        const QString p = dshDir() + QStringLiteral("/daily/")
                          + date.toString(QStringLiteral("yyyy-MM-dd"))
                          + QStringLiteral(".md");
        return QFile::exists(p) ? p : QString();
    };
    services.dshMonthlyDigestPath = [](int y, int m) {
        const QDate date(y, m, 1); // 日取 1 仅校验年月合法
        if (!date.isValid())
            return QString();
        const QString p = dshDir() + QStringLiteral("/monthly/")
                          + date.toString(QStringLiteral("yyyy-MM"))
                          + QStringLiteral(".md");
        return QFile::exists(p) ? p : QString();
    };

    // T-078 M1：桌面端集成装配（patch/迁移） + 心跳监听 + 悬浮球
    ensureDesktopIntegration();
    ensureHeartbeatWatcher();
    applyBallSettings();

    connect(&services, &AppServices::settingsChanged, this, [this] { applyBallSettings(); });
}

// 退出前收口：能力槽撤销防悬垂
void DshModule::shutdown()
{
    if (m_services)
        m_services->dshOpenChat = nullptr;
}

// ---- T-078 M1：桌面端集成装配（init 一次性，全部幂等） ----

void DshModule::ensureDesktopIntegration()
{
    const QString root = dataRoot();

    // 1) 旧 goody 数据目录迁移（T-078 改名：日报/月报随目录更名，幂等）
    const QDir rootDir(root); // 读判定用
    if (rootDir.exists(QStringLiteral("goody")) && !rootDir.exists(QStringLiteral("dsh"))) {
        if (QDir(root).rename(QStringLiteral("goody"), QStringLiteral("dsh")))
            qInfo("DshModule: 旧 goody 数据目录已迁移为 dsh");
        else
            qWarning("DshModule: goody→dsh 目录迁移失败（日报链接沿用旧路径）");
    }

    // 2) MCP patch 幂等写入桌面端 profile（mcp-manager 条目，command 随
    //    当前 exe 形态更新：开发树 build/Release vs 安装形态 {app}）
    const QString exe = QCoreApplication::applicationDirPath()
                        + QStringLiteral("/poptools_mcp_server.exe");
    const QString patchPath = desktopPatchPath();
    QDir().mkpath(QFileInfo(patchPath).absolutePath());
    QFile patchFile(patchPath);
    const QString entryHeader = QStringLiteral("- id: mcp-manager");
    if (!patchFile.exists()) {
        // 全新 patch（官方升级保留用户 patch；首次装配兜底）
        const QString fresh =
            QStringLiteral(
                "# PopTools 桌面能力桥（T-074 M2 能力桥）：把桌面能力以 stdio MCP"
                "\n# 服务器挂进 dsh（由 PopTools 后台服务维护，随主程序更新）。\n")
            + mcpPatchEntry(exe);
        if (patchFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            patchFile.write(fresh.toUtf8());
            qInfo("DshModule: 桌面端 MCP patch 已写入 %s", qUtf8Printable(patchPath));
        }
    } else if (patchFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString existing = QString::fromUtf8(patchFile.readAll());
        patchFile.close();
        if (!existing.contains(entryHeader)) {
            // 用户 patch 已有内容但无 MCP 条目 → 追加（保持用户自定义不动）
            if (patchFile.open(QIODevice::WriteOnly | QIODevice::Append)) {
                patchFile.write(QStringLiteral("\n%1").arg(mcpPatchEntry(exe)).toUtf8());
                qInfo("DshModule: 桌面端 MCP patch 追加 mcp-manager 条目");
            }
        } else if (!existing.contains(exe)) {
            // 条目在但 exe 路径过时（安装形态/目录变化）→ 更新 command 行
            QString updated = existing;
            const QRegularExpression re(
                QStringLiteral("(command: \")([^\"]*poptools_mcp_server\\.exe)(\")"));
            updated.replace(re, QStringLiteral("\\1%1\\3").arg(exe));
            if (updated != existing
                && patchFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                patchFile.write(updated.toUtf8());
                qInfo("DshModule: 桌面端 MCP patch command 已更新为当前 exe");
            }
        }
    }

    // 3) AGENTS.md 人格基线（官方用户全局链根 ~/.dsh/AGENTS.md）。托管检测：
    //    文件含「由 PopTools 维护」= 我们写的，模板升级时刷新；无标记 =
    //    用户文件，存在不覆盖。旧 sidecar 家迁移链保留
    const QString oldAgents = root + QStringLiteral("/dsh-home/AGENTS.md");
    const QString newAgents = desktopHome() + QStringLiteral("/AGENTS.md");
    bool agentsManaged = false;
    {
        QFile cur(newAgents);
        if (cur.open(QIODevice::ReadOnly | QIODevice::Text))
            agentsManaged = QString::fromUtf8(cur.readAll())
                                .contains(QStringLiteral("由 PopTools 维护"));
    }
    if (!QFileInfo::exists(newAgents) || agentsManaged) {
        QString text;
        QFile src(oldAgents);
        if (src.open(QIODevice::ReadOnly | QIODevice::Text)) {
            text = QString::fromUtf8(src.readAll());
            text.replace(QStringLiteral("Goody 管家"), QStringLiteral("DeepSeek Harness"));
            text.replace(QStringLiteral("小管家 Goody"),
                         QStringLiteral("小管家（DeepSeek Harness）"));
        }
        if (text.trimmed().isEmpty())
            text = kAgentsBaseline;
        QDir().mkpath(desktopHome());
        QFile dst(newAgents);
        if (dst.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            dst.write(text.toUtf8());
            qInfo("DshModule: AGENTS.md 人格基线已写入 %s", qUtf8Printable(newAgents));
        }
    }

    // 4) 默认工作区预置（T-083）：空注册表会让桌面端卡在「选择工作区」页；
    //    预置一条开箱即聊（目录放日历记录下，见 ensureDefaultWorkspaceRegistered）
    ensureDefaultWorkspaceRegistered();

    // 5) 日报定时归纳预置（T-083）：cron 定时刷新 + 日报单文件语义
    ensureDailyDigestScheduleRegistered();
}

// MCP 心跳 → 悬浮球呼吸（T-074 M2.5）：dsh agent 每次调用 PopTools 工具，
// poptools_mcp_server 触碰 mcp.heartbeat；10s 无心跳回静默。桌面端形态下
// 该链路不变（mcp_server 数据目录与 PopTools 同源）
void DshModule::ensureHeartbeatWatcher()
{
    const QString root = dataRoot();
    auto *hbWatcher = new QFileSystemWatcher(this);
    if (QDir(root).exists())
        hbWatcher->addPath(root);
    auto *revert = new QTimer(this);
    revert->setSingleShot(true);
    revert->setInterval(10 * 1000);
    connect(revert, &QTimer::timeout, this, [this] {
        m_working = false;
        emit workingChanged(false);
    });
    connect(hbWatcher, &QFileSystemWatcher::directoryChanged, this,
            [this, revert, root](const QString &) {
                if (!QFileInfo::exists(root + QStringLiteral("/mcp.heartbeat")))
                    return;
                QFile::remove(root + QStringLiteral("/mcp.heartbeat"));
                if (!m_working) {
                    m_working = true;
                    emit workingChanged(true);
                }
                revert->start();
            });

    // 日报/月报落盘 → 摘要缓存刷新（T-083 修复「有记录」不出现）：dsh agent
    // 在独立进程写 dsh/daily|monthly，无跨进程通知；QFileSystemWatcher 非递归，
    // 直接监听叶子目录，防抖 500ms 后广播 dshSummariesChanged（CalendarModule
    // 接线 → refreshSummaries(true) 全量重建）
    auto *digestWatcher = new QFileSystemWatcher(this);
    for (const QString &sub : {QStringLiteral("daily"), QStringLiteral("monthly")}) {
        const QString dir = root + QStringLiteral("/dsh/") + sub;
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

// ---- 桌面悬浮球 ----

// 懒建（幂等）：接线单击唤起桌面端、拖动位置持久化、工作呼吸光效
void DshModule::ensureBall()
{
    if (m_ball)
        return;
    m_ball = new DshFloatingBall();
    m_ball->applySavedPosition();
    connect(m_ball, &DshFloatingBall::clicked, this, [this] { openChat(); });
    connect(m_ball, &DshFloatingBall::positionChanged, this,
            [](const QPoint &pos) {
                Settings::instance().setDshBallPos(
                    dshball::ballPosToString(pos));
            });
    connect(this, &DshModule::workingChanged, m_ball, &DshFloatingBall::setWorking);
    // 球建时若已在工作态，立即同步呼吸光效
    m_ball->setWorking(m_working);
    connect(m_ball, &QObject::destroyed, this, [this] { m_ball = nullptr; });
}

// 开关重应用（init 与 settingsChanged 共用）：开=建+显示；关=销毁球。
// 桌面端是独立应用（PopTools 无窗口可见性耦合），球常显
void DshModule::applyBallSettings()
{
    if (Settings::instance().dshBallEnabled()) {
        ensureBall();
        m_ball->applySavedPosition();
        m_ball->show();
    } else if (m_ball) {
        m_ball->deleteLater(); // 关闭=销毁
        m_ball = nullptr;
    }
}

// 唯一唤起点：官方桌面端启动/前置（T-078 M1）。桌面端自带 single-instance
// 锁（第二实例把 second-instance 信号发给首实例后退出，首实例聚焦主窗），
// 已在跑时再启动一次即等价于「前置」。未安装 → 安装向导（T-083：查源→
// 下载→校验→静默装→自动启动，全自动免确认）
void DshModule::openChat()
{
    const QString exe = dshDesktopExe();
    if (!exe.isEmpty() && QFileInfo::exists(exe)) {
        if (!QProcess::startDetached(exe, {}))
            QMessageBox::warning(nullptr, QStringLiteral("DeepSeek Harness"),
                                 QStringLiteral("桌面端启动失败，请手动运行：\n%1").arg(exe));
        return;
    }
    DshSetupWizard::ensureShown(exe);
}

} // namespace poptools
