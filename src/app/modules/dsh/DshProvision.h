#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>

namespace poptools {

// ============================================================
// DshProvision：dsh 桌面端集成预置（P1-2 自 DshModule 拆出，D2 收口）。
// 只做幂等预置与数据迁移，不含任何 UI/服务接线：
//   patch    ~/.dsh/profiles/desktop/cordis.patch.yml 的 mcp-manager 条目
//   人格     ~/.dsh/AGENTS.md 托管基线（含「由 GoodyBox 维护」标记 = 可刷新；
//            旧品牌「由 PopTools 维护」标记同样识别为托管）
//   工作区   ~/.dsh/storages/workspace.json 空表注入默认工作区（T-083）
//   调度     ~/.dsh/storages/schedule.json 空表注入日报 cron 任务（T-083）
//   迁移     旧 goody 数据目录改名、旧 sidecar 家 AGENTS.md 迁移链
// 幂等语义：用户已有/已改造不覆盖；坏档不碰（交官方自愈）；种过留标记
// 不复活；桌面端运行中跳过（其内存注册表随后落盘会覆盖本次改写）。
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
    // 空任务表注入日报 cron 任务：返回是否注入。unit 头缺失（坏档/异构）
    // 或已有任何任务一律不动；scheduledAt = 下一次触发点（cron 0 9-21 * * *,
    // 本机时区即 Asia/Shanghai 口径），由 now 确定性推导，测试可断言精确值
    static bool injectDailyDigestSchedule(QJsonObject &doc, const QDateTime &now);

    // 托管任务升级（P2-2 版本化逐字比对）：schedule.json 里 poptools 任务
    // 的 prompt 与已知旧版模板**逐字相等** → 原位升级到最新版（status/
    // deliveryHistory/触发配置不动，entry.updatedAt 刷新）；等于最新版或
    // 不属于任何已知模板（用户改造）、或任务不存在（用户删过）→ 不动。
    // 不以文本内标记为可覆盖依据（用户可保留标记句改写其余内容）
    static bool upgradeManagedDigestTask(QJsonObject &doc, const QString &nowIso);

    // ---- 模板常量出口（D4：全部模板收进本类，禁再散布）----

    static QString agentsBaseline();     // ~/.dsh/AGENTS.md 人格基线全文
    static QString agentsManagedMark();  // 托管标记检测串（与基线首行同源）
    static QString schedulePrompt();     // 日报 cron prompt 最新版（含月报滚动）
    static QString schedulePromptLegacy(); // 已知旧版 prompt（升级比对基准）
    static QString mcpPatchEntry(const QString &exePath); // patch 条目文本
};

} // namespace poptools
