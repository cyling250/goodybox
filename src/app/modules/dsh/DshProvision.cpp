#include "DshProvision.h"

#include "core/calendar/CalendarSettings.h"
#include "core/paths/Paths.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTime>
#include <QStringList>
#include <QUuid>

#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace poptools {

namespace {

// ---- 模板常量区（D4：模板唯一归属地，升级只改这里；「由 PopTools 维护」
//      标记串被基线首行与托管检测共用，原两处人肉对应已收口）----

const QString &kManagedMark()
{
    static const QString kMark = QStringLiteral("由 GoodyBox 维护");
    return kMark;
}

// 旧品牌托管标记（PopTools 时代写入的 AGENTS.md）：改名后检测须兼容——
// 旧标记文件同样视为托管，否则会被误判成用户文件而永远不刷新
const QString &kManagedMarkLegacy()
{
    static const QString kMark = QStringLiteral("由 PopTools 维护");
    return kMark;
}

// 内置管家人格基线（T-083：T-074 原文随 dsh-home 清理丢失，按其精神重写）。
// 落在官方用户全局链根 ~/.dsh/AGENTS.md（agent-instructions 对 ~/.dsh 与
// ~/.agents 两个全局根等价去重），任何工作区开会话都会注入；存在不覆盖
QString agentsBaselineText()
{
    static const QString kText = QStringLiteral(
        "# DeepSeek Harness 管家基线（%1：托管文件随 GoodyBox 升级"
        "刷新；要手工修改请先删除本行标记）\n"
        "\n"
        "你是 DeepSeek Harness 管家，运行在用户的 Windows 桌面上，经 GoodyBox 的\n"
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
        "  翻译、GoodyBox 设置读写，均有同名域工具，优先用工具取证再回答。\n"
        "\n"
        "## 纪律\n"
        "- 日报/月报每天（月）只有一个文件：再次归纳必须更新原文件（保留原有\n"
        "  条目、增量修订），禁止改名或另存副本；文件不存在才新建。\n"
        "- 月报随日报任务滚动更新：月末窗口（≥28 日）或月报落后超 7 天时，\n"
        "  把本月日报要点增量并入当月月报，同样单文件增量。\n"
        "- 所有数据只存本机；引用活动数据时做本地汇总，不向外发送原文。\n"
        "- 工具失败如实说明，不编造数据；日报只写有证据的条目。\n"
        "- 用简体中文，简洁直接，先结论后细节。\n")
        .arg(kManagedMark());
    return kText;
}

// 日报 cron prompt 版本序列（P2-2 版本化逐字比对的比对基准；末项 = 最新版，
// 新种子与升级目标都用它。新增版本时在尾部追加，旧版永不在原位改写）
const QStringList &schedulePromptVersions()
{
    static const QStringList kVersions = {
        // v1：初版（仅日报三步，T-083 种子）
        QStringLiteral(
            "这是 PopTools 预置的定时归纳任务，供桌面日历展示今日摘要。请：\n"
            "1) 调 poptools_activity_daily 取今天（当地时间）的活动数据；\n"
            "2) 调 poptools_read_daily_digest 读今天已有的日报（如有）；\n"
            "3) 合并归纳后调 poptools_write_daily_digest 写回今天日期的日报。\n"
            "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、\n"
            "增量修订），不存在才新建；禁止改名或另存副本。完成后用一句话说明\n"
            "本次增量即可，不要提问。"),
        // v2：追加月报滚动（P2-1，2026-11-30）
        QStringLiteral(
            "这是 PopTools 预置的定时归纳任务，供桌面日历展示今日摘要。请：\n"
            "1) 调 poptools_activity_daily 取今天（当地时间）的活动数据；\n"
            "2) 调 poptools_read_daily_digest 读今天已有的日报（如有）；\n"
            "3) 合并归纳后调 poptools_write_daily_digest 写回今天日期的日报。\n"
            "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、\n"
            "增量修订），不存在才新建；禁止改名或另存副本。\n"
            "4) 月报滚动：写完日报后，若今日为月末窗口（本月 ≥28 日）或当月月报\n"
            "落后于日报超 7 天，调 poptools_read_monthly_digest 读当月月报、调\n"
            "poptools_write_monthly_digest 滚动更新当月月报（把本月日报要点增量\n"
            "并入，同样单文件增量）；两项条件都不满足则跳过本步。\n"
            "完成后用一句话说明本次增量即可，不要提问。"),
        // v3：品牌改名 GoodyBox（2026-11-30）；prompt 版本化比对基准逐字节保留
        QStringLiteral(
            "这是 GoodyBox 预置的定时归纳任务，供桌面日历展示今日摘要。请：\n"
            "1) 调 poptools_activity_daily 取今天（当地时间）的活动数据；\n"
            "2) 调 poptools_read_daily_digest 读今天已有的日报（如有）；\n"
            "3) 合并归纳后调 poptools_write_daily_digest 写回今天日期的日报。\n"
            "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、\n"
            "增量修订），不存在才新建；禁止改名或另存副本。\n"
            "4) 月报滚动：写完日报后，若今日为月末窗口（本月 ≥28 日）或当月月报\n"
            "落后于日报超 7 天，调 poptools_read_monthly_digest 读当月月报、调\n"
            "poptools_write_monthly_digest 滚动更新当月月报（把本月日报要点增量\n"
            "并入，同样单文件增量）；两项条件都不满足则跳过本步。\n"
            "完成后用一句话说明本次增量即可，不要提问。"),
    };
    return kVersions;
}

// patch 头注释（仅全新 patch 分支写入；追加分支保持用户内容不动）
const QString kPatchHeader = QStringLiteral(
    "# GoodyBox 桌面能力桥（T-074 M2 能力桥）：把桌面能力以 stdio MCP"
    "\n# 服务器挂进 dsh（由 GoodyBox 后台服务维护，随主程序更新）。\n");

// 桌面端是否在跑：进程名快照（tlhelp32，毫秒级一次性，预置路径各一次；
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

// 桌面端 host 家（shared profile runner 无 DSH_HOME 注入时用默认 ~/.dsh，
// 即 Paths::dshHome()；P-073 口径：只认产品实际家）
QString desktopPatchPath()
{
    return Paths::dshHome() + QStringLiteral("/profiles/desktop/cordis.patch.yml");
}

QString workspaceRegistryPath()
{
    return Paths::dshHome() + QStringLiteral("/storages/workspace.json");
}

QString scheduleRegistryPath()
{
    return Paths::dshHome() + QStringLiteral("/storages/schedule.json");
}

// ---- 默认工作区预置（T-083 用户拍板：工作区目录放日历记录下） ----
// 官方桌面端在注册表为空时弹「选择工作区」（首用自动建默认的逻辑会被
// 旧会话残留挡住，见 navigation.ts restoreSelection）；注册表里有工作区
// 则启动即自动连上开空白会话。此处预置一条，注册表已有任何工作区则不动。
// 桌面端运行中跳过（其内存注册表随后落盘会覆盖本次改写），下次再种；
// 种过一次即留标记，用户日后手动删除不复活。
void ensureDefaultWorkspaceRegistered()
{
    const QString marker = Paths::digestDir() + QStringLiteral("/dsh-workspace.seeded");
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
    } else {
        // 首次运行前预创建：与官方自举产物同构（unit 头 + 空全局 + 空表）
        rootObj = DshProvision::workspaceRegistrySkeleton();
    }
    if (!DshProvision::injectDefaultWorkspace(
            rootObj, QUuid::createUuid().toString(QUuid::WithoutBraces), canon, now))
        return;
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
// 用户已有任务、或删过本任务（标记在）则跟随用户；已种任务走版本化升级
//（P2-2：prompt 与已知旧版逐字相等才原位升级）；桌面端运行中跳过
//（其内存注册表随后落盘会覆盖本次改写，同工作区预置的理由）
void ensureDailyDigestScheduleRegistered()
{
    if (dshDesktopRunning())
        return;
    const QString path = scheduleRegistryPath();
    const QString marker = Paths::digestDir() + QStringLiteral("/dsh-schedule.seeded");
    QFile f(path);
    if (!QFileInfo::exists(marker)) {
        // 未种过 → 种子路径（空表注入）
        QJsonObject rootObj;
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            rootObj = QJsonDocument::fromJson(f.readAll()).object();
            f.close();
        } else {
            rootObj = DshProvision::scheduleRegistrySkeleton();
        }
        if (!DshProvision::injectDailyDigestSchedule(rootObj, QDateTime::currentDateTime()))
            return;
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QJsonDocument(rootObj).toJson(QJsonDocument::Compact));
            QFile markerFile(marker);
            if (markerFile.open(QIODevice::WriteOnly))
                markerFile.close();
            qInfo("DshModule: 日报定时归纳任务已预置（cron 0 9-21 * * *）");
        }
        return;
    }
    // 已种过 → 托管升级检查（P2-2 版本化逐字比对；status/历史/触发配置不动）
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return;
    QJsonObject rootObj = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    if (!DshProvision::upgradeManagedDigestTask(
            rootObj, QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)))
        return;
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(rootObj).toJson(QJsonDocument::Compact));
        qInfo("DshModule: 日报定时归纳任务 prompt 已原位升级至最新模板");
    }
}

} // namespace

QString DshProvision::agentsBaseline() { return agentsBaselineText(); }

QString DshProvision::agentsManagedMark() { return kManagedMark(); }

QString DshProvision::schedulePrompt() { return schedulePromptVersions().last(); }

QString DshProvision::schedulePromptLegacy() { return schedulePromptVersions().first(); }

// MCP patch 的 mcp-manager 条目文本（command 随当前 exe 形态生成）。
// 全新写入与追加两条路径共用本函数，生成文本必须逐字符一致（批 6 去重）
QString DshProvision::mcpPatchEntry(const QString &exePath)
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

QJsonObject DshProvision::workspaceRegistrySkeleton()
{
    return QJsonObject{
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

bool DshProvision::injectDefaultWorkspace(QJsonObject &registry,
                                          const QString &workspaceId,
                                          const QString &workspaceDirCanon,
                                          const QString &nowIso)
{
    const QJsonObject global = registry.value(QLatin1String("global")).toObject();
    const QJsonObject workspaces = registry.value(QLatin1String("tables"))
                                       .toObject()
                                       .value(QLatin1String("workspaces"))
                                       .toObject();
    // 只种空注册表：用户已建过（或有记录）一律不动；坏档/未初始化交官方自愈
    if (!global.value(QLatin1String("initialized")).toBool()
        || !global.value(QLatin1String("workspaceIds")).toArray().isEmpty()
        || !workspaces.isEmpty())
        return false;

    QJsonObject newGlobal = global;
    QJsonArray ids = newGlobal.value(QLatin1String("workspaceIds")).toArray();
    ids.append(workspaceId);
    newGlobal.insert(QLatin1String("workspaceIds"), ids);
    QJsonObject tables = registry.value(QLatin1String("tables")).toObject();
    QJsonObject newWorkspaces = workspaces;
    // workspaceRecord（spec.ts）：path 为 fs.realpath 规范路径，时间戳 ISO-8601
    newWorkspaces.insert(workspaceId, QJsonObject{
                                          {QLatin1String("path"),
                                           QDir::toNativeSeparators(workspaceDirCanon)},
                                          {QLatin1String("title"),
                                           QStringLiteral("GoodyBox 默认工作区")},
                                          {QLatin1String("sessionIds"), QJsonArray{}},
                                          {QLatin1String("createdAt"), nowIso},
                                          {QLatin1String("updatedAt"), nowIso}});
    tables.insert(QLatin1String("workspaces"), newWorkspaces);
    registry.insert(QLatin1String("global"), newGlobal);
    registry.insert(QLatin1String("tables"), tables);
    return true;
}

QJsonObject DshProvision::scheduleRegistrySkeleton()
{
    return QJsonObject{
        {QLatin1String("unit"),
         QJsonObject{{QLatin1String("name"), QStringLiteral("schedule")},
                      {QLatin1String("version"), 2}}},
        {QLatin1String("global"), QJsonValue()},
        {QLatin1String("tables"),
         QJsonObject{{QLatin1String("tasks"), QJsonObject{}}}}};
}

bool DshProvision::injectDailyDigestSchedule(QJsonObject &doc, const QDateTime &now)
{
    // 单位头不在（坏档/异构）→ 不动，交官方自愈
    if (doc.value(QLatin1String("unit")).toObject()
            .value(QLatin1String("name")).toString().isEmpty())
        return false;
    QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
    QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
    if (!tasks.isEmpty())
        return false; // 用户已有定时任务：跟随用户

    // scheduledAt = 下一次触发点（cron 整点 9–21，本机即 Asia/Shanghai）：
    // 当前整点 +1h，越出窗口则次日 9 点
    QDateTime next = now;
    next.setTime(QTime(now.time().hour(), 0, 0, 0));
    next = next.addSecs(3600);
    if (next.time().hour() < 9 || next.time().hour() > 21) {
        next = next.addDays(1);
        next.setTime(QTime(9, 0, 0, 0));
    }
    tasks.insert(QStringLiteral("poptools-daily-digest"), QJsonObject{
        {QLatin1String("record"),
         QJsonObject{{QLatin1String("id"), QStringLiteral("poptools-daily-digest")},
                      {QLatin1String("kind"), QStringLiteral("cron")},
                      {QLatin1String("title"), QStringLiteral("GoodyBox 日报定时归纳")},
                      {QLatin1String("prompt"), schedulePromptVersions().last()},
                      {QLatin1String("expression"), QStringLiteral("0 9-21 * * *")},
                      {QLatin1String("timeZone"), QStringLiteral("Asia/Shanghai")},
                      {QLatin1String("scheduledAt"),
                       next.toUTC().toString(QStringLiteral("yyyy-MM-dd'T'hh:mm:ss.zzzZ"))}}},
        {QLatin1String("target"), QJsonObject{{QLatin1String("kind"), QStringLiteral("new_once")}}},
        {QLatin1String("status"), QStringLiteral("active")},
        {QLatin1String("involvedSessionIds"), QJsonArray{}},
        {QLatin1String("createdAt"),
         now.toUTC().toString(Qt::ISODateWithMs)},
        {QLatin1String("updatedAt"),
         now.toUTC().toString(Qt::ISODateWithMs)},
        {QLatin1String("deliveryHistory"),
         QJsonObject{{QLatin1String("records"), QJsonArray{}},
                      {QLatin1String("earlierRecordsUnavailable"), false},
                      {QLatin1String("earlierRecordsPruned"), false}}}});
    tables.insert(QLatin1String("tasks"), tasks);
    doc.insert(QLatin1String("tables"), tables);
    return true;
}

bool DshProvision::upgradeManagedDigestTask(QJsonObject &doc, const QString &nowIso)
{
    const QStringList &versions = schedulePromptVersions();
    if (versions.size() < 2)
        return false; // 无历史版本即无可升级
    QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
    QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
    const QString taskId = QStringLiteral("poptools-daily-digest");
    if (!tasks.contains(taskId))
        return false; // 任务不存在（用户删过）：跟随用户，不复活
    QJsonObject entry = tasks.value(taskId).toObject();
    QJsonObject record = entry.value(QLatin1String("record")).toObject();
    const QString prompt = record.value(QLatin1String("prompt")).toString();
    if (prompt == versions.last())
        return false; // 已是最新
    // 只升级与已知旧版逐字相等的托管任务；其余一律视为用户改造，不动
    const bool knownOld = std::any_of(versions.cbegin(), versions.cend() - 1,
                                      [&prompt](const QString &v) { return v == prompt; });
    if (!knownOld)
        return false;
    record.insert(QLatin1String("prompt"), versions.last());
    record.insert(QLatin1String("title"), QStringLiteral("GoodyBox 日报定时归纳"));
    entry.insert(QLatin1String("record"), record);
    entry.insert(QLatin1String("updatedAt"), nowIso);
    tasks.insert(taskId, entry);
    tables.insert(QLatin1String("tasks"), tasks);
    doc.insert(QLatin1String("tables"), tables);
    return true;
}

// ---- 桌面端集成预置装配（init 一次性，全部幂等） ----

void DshProvision::ensureDesktopIntegration()
{
    const QString root = Paths::dataRoot();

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
                        + QStringLiteral("/goodybox_mcp_server.exe");
    const QString patchPath = desktopPatchPath();
    QDir().mkpath(QFileInfo(patchPath).absolutePath());
    QFile patchFile(patchPath);
    const QString entryHeader = QStringLiteral("- id: mcp-manager");
    if (!patchFile.exists()) {
        // 全新 patch（官方升级保留用户 patch；首次装配兜底）
        if (patchFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            patchFile.write((kPatchHeader + mcpPatchEntry(exe)).toUtf8());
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
            // 条目在但 exe 路径过时（安装形态/目录变化/品牌改名）→ 更新 command 行；
            // 正则同时认旧名 poptools_ 与新名 goodybox_，PopTools 时代的 patch 也能被刷到新 exe
            QString updated = existing;
            const QRegularExpression re(
                QStringLiteral("(command: \")([^\"]*(?:poptools|goodybox)_mcp_server\\.exe)(\")"));
            updated.replace(re, QStringLiteral("\\1%1\\3").arg(exe));
            if (updated != existing
                && patchFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                patchFile.write(updated.toUtf8());
                qInfo("DshModule: 桌面端 MCP patch command 已更新为当前 exe");
            }
        }
    }

    // 3) AGENTS.md 人格基线（官方用户全局链根 ~/.dsh/AGENTS.md）。托管检测：
    //    文件含托管标记 = 我们写的，模板升级时刷新；无标记 = 用户文件，
    //    存在不覆盖。旧 sidecar 家迁移链保留
    const QString oldAgents = root + QStringLiteral("/dsh-home/AGENTS.md");
    const QString newAgents = Paths::dshHome() + QStringLiteral("/AGENTS.md");
    bool agentsManaged = false;
    {
        QFile cur(newAgents);
        if (cur.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString text = QString::fromUtf8(cur.readAll());
            agentsManaged = text.contains(kManagedMark())
                            || text.contains(kManagedMarkLegacy()); // PopTools 时代旧标记
        }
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
            text = agentsBaselineText();
        QDir().mkpath(Paths::dshHome());
        QFile dst(newAgents);
        if (dst.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            dst.write(text.toUtf8());
            qInfo("DshModule: AGENTS.md 人格基线已写入 %s", qUtf8Printable(newAgents));
        }
    }

    // 4) 默认工作区预置（T-083）：空注册表会让桌面端卡在「选择工作区」页；
    //    预置一条开箱即聊（目录放日历记录下）
    ensureDefaultWorkspaceRegistered();

    // 5) 日报定时归纳预置（T-083）：cron 定时刷新 + 日报单文件语义
    ensureDailyDigestScheduleRegistered();
}

} // namespace poptools
