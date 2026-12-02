#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <optional>

namespace goodybox {

// ============================================================
// DshProvision：dsh 集成预置（P1-2 自 DshModule 拆出，D2 收口）。
// 只做幂等预置与数据迁移，不含任何 UI/服务接线：
//   patch    $DSH_HOME/profiles/web/cordis.patch.yml 的 mcp-manager 条目
//            （T-104 起宿主为网页 DSH sidecar；DSH_HOME=Paths::dshHome()
//            托管家单层口径，旧 ~/.dsh 桌面端家已随 T-104 退役）
//   人格     $DSH_HOME/AGENTS.md 托管基线（含「由 GoodyBox 维护」标记 =
//            可刷新；T-101 起不再保留旧品牌标记兼容）
//   工作区   $DSH_HOME/storages/workspace.json 空表注入默认工作区（T-083）
//   调度     $DSH_HOME/storages/schedule.json 空表注入日报 cron 任务（T-083）
//   迁移     旧 goody 数据目录改名、旧 sidecar 家 AGENTS.md 迁移链
// 幂等语义：用户已有/已改造不覆盖；坏档不碰（交官方自愈）；种过留标记
// 不复活；DSH 宿主进程运行中跳过（其内存注册表随后落盘会覆盖本次改写）。
//
// JSON 构造抽为纯函数（P1-3）：uuid/时间戳/工作区目录由参数注入，
// domain_tests 直测「空表注入/已有不覆盖/坏档不碰」；模板文本唯一归属
// 本类常量区（D4 收口，升级只改这里）；路径口径统一走 core/paths/Paths（D1）。
// ============================================================
class DshProvision
{
public:
    // init 一次性装配（原 DshModule::ensureDesktopIntegration 全量搬入）。
    // 全部步骤幂等；失败静默（qInfo/qWarning 留痕），不阻断模块装配
    static void ensureDesktopIntegration();

    // ---- 纯函数（domain_tests 锚点；不触盘、不取系统钟）----

    // workspace.json v2 自举骨架（与官方 unit 头 + 空全局 + 空表同构；
    // 首次运行前预创建用）
    static QJsonObject workspaceRegistrySkeleton();
    // 空注册表注入默认工作区：in-place 改 registry，返回是否注入。
    // 已初始化且「全局无 id + 表空」才注入；未初始化（坏档/异构）或已有
    // 任何工作区一律不动。workspaceId 由调用方注入（QUuid），目录为
    // canonical 规范路径，时间戳 ISO-8601
    static bool injectDefaultWorkspace(QJsonObject &registry,
                                       const QString &workspaceId,
                                       const QString &workspaceDirCanon,
                                       const QString &nowIso);

    // schedule.json v2 自举骨架
    static QJsonObject scheduleRegistrySkeleton();
    // schedule.json 原始字节判定（ensureScheduledTasksOnDisk 抽纯，单测直测）：
    // 空字节（文件不存在/空文件）→ 空表骨架；字节可解析但缺合法 unit 头
    //（坏档/异构/截断，含 "{}"）→ nullopt（调用方本跳过不写：坏档不碰）；
    // 合法 → 原样解析结果
    static std::optional<QJsonObject> parseScheduleDoc(const QByteArray &raw);
    // 空任务表注入日报 cron 任务：返回是否注入。unit 头缺失（坏档/异构）
    // 或已有任何任务一律不动；scheduledAt = 下一整点（T-089 起全天每小时
    // 0 * * * *，本机时区即 Asia/Shanghai 口径），由 now 确定性推导，测试
    // 可断言精确值
    static bool injectDailyDigestSchedule(QJsonObject &doc, const QDateTime &now);

    // 托管任务升级（P2-2 版本化逐字比对）：schedule.json 里 goodybox 日报
    // 任务的 prompt 与已知旧版模板**逐字相等** → 原位升级到最新版；prompt
    // 已是最新但触发表达式是旧窗口（0 9-21）→ 只补表达式产品升级（T-089
    // 全天每小时）。status/deliveryHistory 不动，entry.updatedAt 刷新；
    // prompt 不属于任何已知模板（用户改造）或任务不存在（用户删过）→
    // 不动。不以文本内标记为可覆盖依据（用户可保留标记句改写其余内容）。
    // target 亦属托管字段（T-099）：new_once / 被钉死的 session → new
    //（每次投递新建会话 + create.cwd 关联默认工作区），同样以 prompt 逐字
    // 相等认托管身份
    static bool upgradeManagedDigestTask(QJsonObject &doc, const QString &nowIso);

    // 待办自动管理任务的版本化升级（T-095：prompt-only，语义同上——仅与
    // 已知旧版逐字相等的托管任务原位升到 todoPromptVersions 最新版；
    // T-099 追加 target 托管升级，语义同日报）
    static bool upgradeManagedTodoTask(QJsonObject &doc, const QString &nowIso);
    // 月报探查任务的版本化升级（T-098：语义同上——仅与已知旧版逐字相等的
    // 托管任务原位升到 monthlyProbePromptVersions 最新版；T-099 追加
    // target 托管升级，语义同日报）
    static bool upgradeManagedMonthlyProbe(QJsonObject &doc, const QString &nowIso);

    // ---- T-089：三条托管任务（记录/月报探查/待办自动管理）----
    // 空任务表一次性种子：注入日报 + 月报探查（+ 待办自动管理，开关开时）。
    // 语义同 injectDailyDigestSchedule（unit 头缺失或表非空 → 不动）
    static bool injectDefaultSchedules(QJsonObject &doc, bool todoAutoManage,
                                       const QDateTime &now);
    // 已种用户的增量同步（幂等，可反复执行）：
    //   * 日报任务 → upgradeManagedDigestTask（版本化）
    //   * 待办自动管理 → upgradeManagedTodoTask（T-095 版本化）+ 开关权威
    //   * 月报探查 → upgradeManagedMonthlyProbe（T-098 版本化）；无且
    //     !monthlySeeded（首次）则注入；已种过且任务不在 = 用户删过 → 不复活
    //   * 待办自动管理 → 开关为唯一权威：开且无则注入（开关开=用户要它，
    //     桌面端内删除以开关为准）；关且有则移除
    // 返回是否发生变更（落盘判断）；unit 头缺失（坏档）→ 不动
    static bool syncScheduledTasks(QJsonObject &doc, bool todoAutoManage,
                                   bool monthlySeeded, const QString &nowIso);
    // 文件级入口（ensure 流程与设置开关槽共用）：桌面端运行中静默跳过
    //（其内存注册表随后落盘会覆盖外部改写，下次再补）；种子/同步标记
    //（dsh-schedule.seeded / dsh-schedule.monthly.seeded）落 digestDir
    static void ensureScheduledTasksOnDisk(bool todoAutoManage);
    // 桌面端进程快照检测（tlhelp32 毫秒级一次性；T-089 批注保活看门狗复用，
    // 原匿名实现公开化）。进程名固定 "DeepSeek Harness.exe"。
    // 口径 = 任意同名实例（预置写入的运行中跳过语义：别人的桌面端共享同一
    // ~/.dsh，同样不该被外部改写）
    static bool dshDesktopRunning();

    // ---- T-093 批注（2026-12-01 用户指示）：GoodyBox 退出时连带退出我们
    //      安装位的桌面端；保活看门狗只认自家安装位实例 ----

    // 我们安装位的桌面端是否在跑：dshDesktopRunning 的安装位严判版（保活看
    // 门狗专用——用户自装/另开的同名 Harness 不算数，防「误判已启动而跳过
    // 拉起」致托管任务停摆）
    static bool ourDesktopRunning();
    // 退出我们安装位的桌面端（taskkill 优雅 → 宽限轮询 → /F 只认安装位
    // 路径），连带收口引用我们 mcp-server 的 node 残留与 mcp-server 本体
    //（P-075 教训镜像版：不杀复活母体，杀 server 也是白杀）。
    // mcpServerPath：与 GoodyBox 同目录的 goodybox_mcp_server.exe 完整路径。
    // 供 DshModule::shutdown 在应用退出路径调用（保活定时器已停，退出后
    // 不会有任何机制复活桌面端）
    static void shutdownOurDesktop(const QString &mcpServerPath);

    // ---- T-104 网页 DSH（sidecar 宿主；桌面端形态退役后的执行宿主）----

    // 网页 DSH 运行时定位（dev 口径：tools/ 与 build/ 同仓库层，优先
    // <appDir>/tools 回退 <appDir>/../../tools；Phase 3 bundle 化后前者即命中）。
    // 未部署返回空串（看门狗静默跳过，不弹任何向导）
    static QString webDshNodeExe(); // tools/node/current/node.exe
    static QString webDshBinJs();   // tools/dsh/.../dsh/lib/bin.js
    // 我们 tools 树的 node sidecar 是否在跑（tlhelp32 快照 + node.exe 完整
    // 路径认亲——系统其他 node 一律不算）
    static bool dshWebRunning();
    // 退出我们 tools 树的 sidecar 与其 mcp-server：node 无窗口无优雅通道，
    // 直接 /F（dsh 存储走 atomic-write，断电安全）；随后按 P-075 镜像收口
    // mcp-server。供 DshModule::shutdown 连退调用
    static void shutdownOurWebDsh(const QString &mcpServerPath);

    // ---- 模板常量出口（D4：全部模板收进本类，禁再散布）----

    static QString agentsBaseline();     // ~/.dsh/AGENTS.md 人格基线全文
    static QString agentsManagedMark();  // 托管标记检测串（与基线首行同源）
    static QString schedulePrompt();     // 日报 cron prompt 最新版（T-089 只做本日记录）
    static QString schedulePromptLegacy(); // 已知旧版 prompt（升级比对基准）
    static QString monthlyProbePrompt(); // 月报探查任务 prompt（T-089）
    static QString todoAutoManagePrompt(); // 待办自动管理任务 prompt（T-089，最新版）
    // 已知旧版待办 prompt（T-095 升级比对基准；同 schedulePromptLegacy 口径）
    static QString todoAutoManagePromptLegacy();
    static QString mcpPatchEntry(const QString &exePath); // patch 条目文本
};

} // namespace goodybox
