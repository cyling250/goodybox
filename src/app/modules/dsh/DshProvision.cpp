#include "DshProvision.h"

#include "core/calendar/CalendarSettings.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "core/update/DshDesktopSetupService.h" // dshDesktopExePath（安装位口径共用）

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>
#include <QTime>
#include <QStringList>
#include <QUuid>

#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace goodybox {

namespace {

// ---- 模板常量区（D4：模板唯一归属地，升级只改这里；「由 GoodyBox 维护」
//      标记串被基线首行与托管检测共用，原两处人肉对应已收口）----

const QString &kManagedMark()
{
    static const QString kMark = QStringLiteral("由 GoodyBox 维护");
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
        "MCP 工具集（goodybox）感知与操作本机。\n"
        "\n"
        "## 能力与数据约定\n"
        "- 活动数据：活动监控开启时，键入文本、窗口时间线、剪贴板流按天存本地，\n"
        "  用 goodybox_activity_daily 按需查询；密码与高熵敏感串已打码。\n"
        "- 日报/月报：归纳「本日工作记录/月报」时，先取活动数据，再经\n"
        "  goodybox_write_daily_digest / goodybox_write_monthly_digest 写入约定\n"
        "  路径——日：dsh/daily/YYYY-MM-DD.md，月：dsh/monthly/YYYY-MM.md\n"
        "  （桌面日历按此约定显示「有记录」标识与摘要入口）。\n"
        "- 其余桌面工具：日历日程、桌面收纳盒、截图历史（近 30 天 OCR 标注）、\n"
        "  翻译、GoodyBox 设置读写，均有同名域工具，优先用工具取证再回答。\n"
        "\n"
        "## 纪律\n"
        "- 日报/月报每天（月）只有一个文件：再次归纳必须更新原文件（保留原有\n"
        "  条目、增量修订），禁止改名或另存副本；文件不存在才新建。\n"
        "- 月报只记录本日之前的内容，绝不把本日写进当月月报（本日的记录由\n"
        "  每小时归纳任务负责）。月报探查任务每天 4:00 补收缺漏；你在一天中\n"
        "  第一次被唤起时若发现当月月报缺了本日之前的日报要点，也顺手补上。\n"
        "- 待办（桌面日历代办）经 goodybox_todo_* 工具增删改查；待办自动管理\n"
        "  任务每小时运行（可在 GoodyBox 设置页开关），代写代办宁少勿滥、\n"
        "  只动有证据的条目，日期自行推断。\n"
        "- 每条代办标题严格压缩到 10 个汉字以内——超长的先归纳压缩再写入，\n"
        "  这是硬约束（桌面日历格子空间有限，长文字会破坏排版）；细节与上下文\n"
        "  放 desc 简介（任意长度，卡片展开可见），标题只留要点。\n"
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
            "这是 GoodyBox 预置的定时归纳任务，供桌面日历展示今日摘要。请：\n"
            "1) 调 goodybox_activity_daily 取今天（当地时间）的活动数据；\n"
            "2) 调 goodybox_read_daily_digest 读今天已有的日报（如有）；\n"
            "3) 合并归纳后调 goodybox_write_daily_digest 写回今天日期的日报。\n"
            "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、\n"
            "增量修订），不存在才新建；禁止改名或另存副本。完成后用一句话说明\n"
            "本次增量即可，不要提问。"),
        // v2：追加月报滚动（P2-1，2026-11-30）
        QStringLiteral(
            "这是 GoodyBox 预置的定时归纳任务，供桌面日历展示今日摘要。请：\n"
            "1) 调 goodybox_activity_daily 取今天（当地时间）的活动数据；\n"
            "2) 调 goodybox_read_daily_digest 读今天已有的日报（如有）；\n"
            "3) 合并归纳后调 goodybox_write_daily_digest 写回今天日期的日报。\n"
            "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、\n"
            "增量修订），不存在才新建；禁止改名或另存副本。\n"
            "4) 月报滚动：写完日报后，若今日为月末窗口（本月 ≥28 日）或当月月报\n"
            "落后于日报超 7 天，调 goodybox_read_monthly_digest 读当月月报、调\n"
            "goodybox_write_monthly_digest 滚动更新当月月报（把本月日报要点增量\n"
            "并入，同样单文件增量）；两项条件都不满足则跳过本步。\n"
            "完成后用一句话说明本次增量即可，不要提问。"),
        // v3：品牌改名 GoodyBox（2026-11-30）；prompt 版本化比对基准逐字节保留
        QStringLiteral(
            "这是 GoodyBox 预置的定时归纳任务，供桌面日历展示今日摘要。请：\n"
            "1) 调 goodybox_activity_daily 取今天（当地时间）的活动数据；\n"
            "2) 调 goodybox_read_daily_digest 读今天已有的日报（如有）；\n"
            "3) 合并归纳后调 goodybox_write_daily_digest 写回今天日期的日报。\n"
            "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、\n"
            "增量修订），不存在才新建；禁止改名或另存副本。\n"
            "4) 月报滚动：写完日报后，若今日为月末窗口（本月 ≥28 日）或当月月报\n"
            "落后于日报超 7 天，调 goodybox_read_monthly_digest 读当月月报、调\n"
            "goodybox_write_monthly_digest 滚动更新当月月报（把本月日报要点增量\n"
            "并入，同样单文件增量）；两项条件都不满足则跳过本步。\n"
            "完成后用一句话说明本次增量即可，不要提问。"),
        // v4：T-089（2026-11-30 用户裁决）全天每小时 + 只做本日记录——
        // 月报职责移交月报探查任务（本任务不再碰月报）；本小时无数据空转跳过
        QStringLiteral(
            "这是 GoodyBox 预置的定时归纳任务，供桌面日历展示今日摘要。请：\n"
            "1) 调 goodybox_activity_daily 取今天（当地时间）的活动数据；\n"
            "2) 调 goodybox_read_daily_digest 读今天已有的日报（如有）；\n"
            "3) 合并归纳后调 goodybox_write_daily_digest 写回今天日期的日报——\n"
            "   本任务每小时执行一次，每次都是对本日记录的增量更新（保留原有\n"
            "   条目，把最新的键入与活动补充进去）。\n"
            "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、\n"
            "增量修订），不存在才新建；禁止改名或另存副本。本小时没有新活动\n"
            "数据时只回一句「本小时无新增活动」，不要改写文件。\n"
            "完成后用一句话说明本次增量即可，不要提问。"),
        // v5：T-098（2026-12-01 用户指示）每次任务新建会话关联 GoodyBox 默认
        // 工作区、跑完即删会话——把常驻上下文压到最低
        QStringLiteral(
            "这是 GoodyBox 预置的定时归纳任务，供桌面日历展示今日摘要。请：\n"
            "0) 新建一个空白会话并关联 GoodyBox 默认工作区，在本会话内执行下述\n"
            "   全部步骤（不要接着旧会话继续）；\n"
            "1) 调 goodybox_activity_daily 取今天（当地时间）的活动数据；\n"
            "2) 调 goodybox_read_daily_digest 读今天已有的日报（如有）；\n"
            "3) 合并归纳后调 goodybox_write_daily_digest 写回今天日期的日报——\n"
            "   本任务每小时执行一次，每次都是对本日记录的增量更新（保留原有\n"
            "   条目，把最新的键入与活动补充进去）。\n"
            "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、\n"
            "增量修订），不存在才新建；禁止改名或另存副本。本小时没有新活动\n"
            "数据时只回一句「本小时无新增活动」，不要改写文件。\n"
            "完成后用一句话说明本次增量，然后删除本会话（降低上下文占用），\n"
            "不要提问。"),
        // v6：T-099（2026-12-01 用户查证裁决）target 改 new——每次投递由桌面
        // 端新建全新会话并按 create.cwd 关联 GoodyBox 默认工作区，投递天然落
        // 在新会话里，v5 的 step-0「新建会话」补丁撤除（再建反而多生一层）；
        // 「跑完删除本会话」保留
        QStringLiteral(
            "这是 GoodyBox 预置的定时归纳任务，供桌面日历展示今日摘要。请：\n"
            "1) 调 goodybox_activity_daily 取今天（当地时间）的活动数据；\n"
            "2) 调 goodybox_read_daily_digest 读今天已有的日报（如有）；\n"
            "3) 合并归纳后调 goodybox_write_daily_digest 写回今天日期的日报——\n"
            "   本任务每小时执行一次，每次都是对本日记录的增量更新（保留原有\n"
            "   条目，把最新的键入与活动补充进去）。\n"
            "规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、\n"
            "增量修订），不存在才新建；禁止改名或另存副本。本小时没有新活动\n"
            "数据时只回一句「本小时无新增活动」，不要改写文件。\n"
            "完成后用一句话说明本次增量，然后删除本会话（降低上下文占用），\n"
            "不要提问。"),
    };
    return kVersions;
}

// 月报探查任务 prompt 版本序列（T-098 起版本化，比对基准同日报/待办任务：
// 末项 = 最新版，新种子与升级目标都用它。新增版本时在尾部追加，旧版永不
// 在原位改写）
const QStringList &monthlyProbePromptVersions()
{
    static const QStringList kVersions = {
        // v1：初版（T-089 种子，2026-11-30 用户裁决：月报只在每天 4:00 做、
        // 只记录本日之前；每小时任务不再碰月报）
        QStringLiteral(
            "这是 GoodyBox 预置的月报探查任务（每天 4:00）。请：\n"
            "1) 调 goodybox_digest_list 列出本月本日之前的全部日报与当月月报；\n"
            "2) 调 goodybox_read_monthly_digest 读当月月报，对照检查是否收录了\n"
            "   本日之前每个有日报的日子的要点；\n"
            "3) 有缺漏就把缺的日报要点增量并入当月月报（goodybox_write_monthly_digest，\n"
            "   单文件增量修订）；没有缺漏就不写文件，只回一句「当月月报无缺漏」。\n"
            "铁律：当月月报只记录本日之前的内容，绝不把本日写进当月月报；本日的\n"
            "记录由每小时归纳任务负责。\n"
            "完成后用一句话说明结果即可，不要提问。"),
        // v2：T-098（2026-12-01 用户指示）新建会话关联 GoodyBox 默认工作区、
        // 跑完删除会话
        QStringLiteral(
            "这是 GoodyBox 预置的月报探查任务（每天 4:00）。请：\n"
            "0) 新建一个空白会话并关联 GoodyBox 默认工作区，在本会话内执行下述\n"
            "   全部步骤（不要接着旧会话继续）；\n"
            "1) 调 goodybox_digest_list 列出本月本日之前的全部日报与当月月报；\n"
            "2) 调 goodybox_read_monthly_digest 读当月月报，对照检查是否收录了\n"
            "   本日之前每个有日报的日子的要点；\n"
            "3) 有缺漏就把缺的日报要点增量并入当月月报（goodybox_write_monthly_digest，\n"
            "   单文件增量修订）；没有缺漏就不写文件，只回一句「当月月报无缺漏」。\n"
            "铁律：当月月报只记录本日之前的内容，绝不把本日写进当月月报；本日的\n"
            "记录由每小时归纳任务负责。\n"
            "完成后用一句话说明结果，然后删除本会话（降低上下文占用），不要提问。"),
        // v3：T-099（2026-12-01）target 改 new（每次投递新建会话）——撤除
        // v2 的 step-0 补丁，语义同日报 v6；「跑完删除本会话」保留
        QStringLiteral(
            "这是 GoodyBox 预置的月报探查任务（每天 4:00）。请：\n"
            "1) 调 goodybox_digest_list 列出本月本日之前的全部日报与当月月报；\n"
            "2) 调 goodybox_read_monthly_digest 读当月月报，对照检查是否收录了\n"
            "   本日之前每个有日报的日子的要点；\n"
            "3) 有缺漏就把缺的日报要点增量并入当月月报（goodybox_write_monthly_digest,\n"
            "   单文件增量修订）；没有缺漏就不写文件，只回一句「当月月报无缺漏」。\n"
            "铁律：当月月报只记录本日之前的内容，绝不把本日写进当月月报；本日的\n"
            "记录由每小时归纳任务负责。\n"
            "完成后用一句话说明结果，然后删除本会话（降低上下文占用），不要提问。"),
    };
    return kVersions;
}

const QString &monthlyProbePromptText()
{
    return monthlyProbePromptVersions().last();
}

// 待办自动管理任务 prompt 版本序列（T-095 起版本化，比对基准同日报任务：
// 末项 = 最新版，新种子与升级目标都用它。新增版本时在尾部追加，旧版永不
// 在原位改写）
const QStringList &todoPromptVersions()
{
    static const QStringList kVersions = {
        // v0：T-089 真实原始种子（2026-11-30 落盘，无字数约束）——T-091 曾在
        // 源码原位改写种子，T-095 建版本链时把改写版误记为初版，真种子漏收；
        // 本机活档正停在此版，逐字比对认不出而从未升级（P-093）。T-099 补录
        // 原文恢复升级链（原文取自 8de1fbc，逐字不动）
        QStringLiteral(
            "这是 GoodyBox 预置的待办自动管理任务（每小时）。请：\n"
            "1) 调 goodybox_activity_daily 取今天的活动数据、调 goodybox_read_daily_digest\n"
            "   读今天的记录，从中找出隐含的待办线索（用户说过要做、要记住、要跟进的事）；\n"
            "2) 调 goodybox_todo_list 看今天起未来 7 天的已有代办；\n"
            "3) 增删改查：新线索用 goodybox_todo_add 写入（自行推断它是某年某月某日\n"
            "   要做的事——今天、明天或未来某天；能确定时刻就写 HH:mm，不确定就不写\n"
            "   time 当全天代办）；记录显示已经做掉的用 goodybox_todo_complete 标记\n"
            "   完成；已作废或写错的用 goodybox_todo_edit / goodybox_todo_delete 修正。\n"
            "纪律：宁少勿滥——只动有证据的代办（用户明确说过或记录明确指向），\n"
            "推断不出日期的不要硬写；先查已有代办避免重复添加；单次执行新增不超过\n"
            "5 条；本小时没有可动的就只回一句「无代办变化」，不要提问。"),
        // v1：T-091 修订（25 汉字口径；原注「T-089 种子」系 P-093 断链根源，
        // 真实种子见 v0）
        QStringLiteral(
            "这是 GoodyBox 预置的待办自动管理任务（每小时）。请：\n"
            "1) 调 goodybox_activity_daily 取今天的活动数据、调 goodybox_read_daily_digest\n"
            "   读今天的记录，从中找出隐含的待办线索（用户说过要做、要记住、要跟进的事）；\n"
            "2) 调 goodybox_todo_list 看今天起未来 7 天的已有代办；\n"
            "3) 增删改查：新线索用 goodybox_todo_add 写入（自行推断它是某年某月某日\n"
            "   要做的事——今天、明天或未来某天；能确定时刻就写 HH:mm，不确定就不写\n"
            "   time 当全天代办）；记录显示已经做掉的用 goodybox_todo_complete 标记\n"
            "   完成；已作废或写错的用 goodybox_todo_edit / goodybox_todo_delete 修正。\n"
            "纪律：宁少勿滥——只动有证据的代办（用户明确说过或记录明确指向），\n"
            "推断不出日期的不要硬写；先查已有代办避免重复添加；单次执行新增不超过\n"
            "5 条；每条代办内容严格压缩到 25 个汉字以内，超长的先归纳压缩再写入\n"
            "（硬约束，桌面日历格子空间有限）；本小时没有可动的就只回一句「无代办\n"
            "变化」，不要提问。"),
        // v2：T-095 卡片化（2026-12-01）：标题 ≤10 字 + desc 简介，与
        // todo_add/edit 增参、AGENTS.md 基线同批改口径
        QStringLiteral(
            "这是 GoodyBox 预置的待办自动管理任务（每小时）。请：\n"
            "1) 调 goodybox_activity_daily 取今天的活动数据、调 goodybox_read_daily_digest\n"
            "   读今天的记录，从中找出隐含的待办线索（用户说过要做、要记住、要跟进的事）；\n"
            "2) 调 goodybox_todo_list 看今天起未来 7 天的已有代办；\n"
            "3) 增删改查：新线索用 goodybox_todo_add 写入（自行推断它是某年某月某日\n"
            "   要做的事——今天、明天或未来某天；能确定时刻就写 HH:mm，不确定就不写\n"
            "   time 当全天代办）；记录显示已经做掉的用 goodybox_todo_complete 标记\n"
            "   完成；已作废或写错的用 goodybox_todo_edit / goodybox_todo_delete 修正。\n"
            "纪律：宁少勿滥——只动有证据的代办（用户明确说过或记录明确指向），\n"
            "推断不出日期的不要硬写；先查已有代办避免重复添加；单次执行新增不超过\n"
            "5 条；每条代办标题严格 ≤10 个汉字，细节与上下文放 desc 简介（任意\n"
            "长度，卡片展开可见），超长的先归纳压缩再写标题（硬约束，桌面日历\n"
            "格子空间有限）；本小时没有可动的就只回一句「无代办变化」，不要提问。"),
        // v3：T-098（2026-12-01 用户指示）每次任务新建会话关联 GoodyBox 默认
        // 工作区、跑完即删会话——把常驻上下文压到最低
        QStringLiteral(
            "这是 GoodyBox 预置的待办自动管理任务（每小时）。请：\n"
            "0) 新建一个空白会话并关联 GoodyBox 默认工作区，在本会话内执行下述\n"
            "   全部步骤（不要接着旧会话继续）；\n"
            "1) 调 goodybox_activity_daily 取今天的活动数据、调 goodybox_read_daily_digest\n"
            "   读今天的记录，从中找出隐含的待办线索（用户说过要做、要记住、要跟进的事）；\n"
            "2) 调 goodybox_todo_list 看今天起未来 7 天的已有代办；\n"
            "3) 增删改查：新线索用 goodybox_todo_add 写入（自行推断它是某年某月某日\n"
            "   要做的事——今天、明天或未来某天；能确定时刻就写 HH:mm，不确定就不写\n"
            "   time 当全天代办）；记录显示已经做掉的用 goodybox_todo_complete 标记\n"
            "   完成；已作废或写错的用 goodybox_todo_edit / goodybox_todo_delete 修正。\n"
            "纪律：宁少勿滥——只动有证据的代办（用户明确说过或记录明确指向），\n"
            "推断不出日期的不要硬写；先查已有代办避免重复添加；单次执行新增不超过\n"
            "5 条；每条代办标题严格 ≤10 个汉字，细节与上下文放 desc 简介（任意\n"
            "长度，卡片展开可见），超长的先归纳压缩再写标题（硬约束，桌面日历\n"
            "格子空间有限）；本小时没有可动的就只回一句「无代办变化」。\n"
            "完成后用一句话说明结果，然后删除本会话（降低上下文占用），不要提问。"),
        // v4：T-099（2026-12-01）target 改 new（每次投递新建会话）——撤除
        // v3 的 step-0 补丁，语义同日报 v6；「跑完删除本会话」保留
        QStringLiteral(
            "这是 GoodyBox 预置的待办自动管理任务（每小时）。请：\n"
            "1) 调 goodybox_activity_daily 取今天的活动数据、调 goodybox_read_daily_digest\n"
            "   读今天的记录，从中找出隐含的待办线索（用户说过要做、要记住、要跟进的事）；\n"
            "2) 调 goodybox_todo_list 看今天起未来 7 天的已有代办；\n"
            "3) 增删改查：新线索用 goodybox_todo_add 写入（自行推断它是某年某月某日\n"
            "   要做的事——今天、明天或未来某天；能确定时刻就写 HH:mm，不确定就不写\n"
            "   time 当全天代办）；记录显示已经做掉的用 goodybox_todo_complete 标记\n"
            "   完成；已作废或写错的用 goodybox_todo_edit / goodybox_todo_delete 修正。\n"
            "纪律：宁少勿滥——只动有证据的代办（用户明确说过或记录明确指向），\n"
            "推断不出日期的不要硬写；先查已有代办避免重复添加；单次执行新增不超过\n"
            "5 条；每条代办标题严格 ≤10 个汉字，细节与上下文放 desc 简介（任意\n"
            "长度，卡片展开可见），超长的先归纳压缩再写标题（硬约束，桌面日历\n"
            "格子空间有限）；本小时没有可动的就只回一句「无代办变化」。\n"
            "完成后用一句话说明结果，然后删除本会话（降低上下文占用），不要提问。"),
    };
    return kVersions;
}

const QString &todoAutoManagePromptText()
{
    return todoPromptVersions().last();
}

// ---- 托管任务身份常量（T-089）----
constexpr const char *kDigestTaskId = "goodybox-daily-digest";
constexpr const char *kMonthlyProbeTaskId = "goodybox-monthly-probe";
constexpr const char *kTodoAutoManageTaskId = "goodybox-todo-automanage";
// 日报任务 v4 起全天每小时（旧窗口 0 9-21 * * * 的升级目标）
constexpr const char *kDigestExpression = "0 * * * *";

QString scheduleRegistryPath()
{
    return Paths::dshHome() + QStringLiteral("/storages/schedule.json");
}

// patch 头注释（仅全新 patch 分支写入；追加分支保持用户内容不动）
const QString kPatchHeader = QStringLiteral(
    "# GoodyBox 桌面能力桥（T-074 M2 能力桥）：把桌面能力以 stdio MCP"
    "\n# 服务器挂进 dsh（由 GoodyBox 后台服务维护，随主程序更新）。\n");

// 桌面端是否在跑：进程名快照（tlhelp32，毫秒级一次性；预置路径各一次 +
// T-089 保活看门狗 60s 周期——快照量级与既有先例同源，不构成主线程红线问题）。
// 实现体在匿名命名空间外（MSVC：成员函数禁止定义于无名命名空间，同前两函数）

// 网页 DSH（T-104 sidecar 宿主）patch：DSH_HOME=Paths::dshHome() 注入后，
// CLI 按 $DSH_HOME/profiles/web 装载 profile，patch 即该目录 cordis.patch.yml
QString webPatchPath()
{
    return Paths::dshHome() + QStringLiteral("/profiles/web/cordis.patch.yml");
}

QString workspaceRegistryPath()
{
    return Paths::dshHome() + QStringLiteral("/storages/workspace.json");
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
    if (canon.isEmpty() || DshProvision::dshWebRunning()
        || DshProvision::dshDesktopRunning())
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

// 托管任务 target.create.cwd：GoodyBox 默认工作区目录（T-083 预置的同一
// 目录；ensureDefaultWorkspaceRegistered 在步骤 4 先行 mkpath，此处可解析）
QString managedTargetCwd()
{
    const QString wsDir = CalendarSettings::dataDir() + QStringLiteral("/dsh-workspace");
    const QString canon = QDir(wsDir).canonicalPath();
    return canon.isEmpty() ? wsDir : canon;
}

// T-099 托管任务投递目标：new = 每次投递新建全新会话（桌面端 schedule
// domain v2 target 三态中唯一「每次新会话」语义；new_once 实为「仅首次
// 新建、其后复用」，T-098 误用致任务首跑后被钉死单会话，见 P-093）；
// create.cwd 关联 GoodyBox 默认工作区
QJsonObject managedTaskTarget()
{
    return QJsonObject{{QLatin1String("kind"), QStringLiteral("new")},
                       {QLatin1String("create"),
                        QJsonObject{{QLatin1String("cwd"), managedTargetCwd()}}}};
}

// 单条托管任务的完整注入（record/target/status/history 全套，T-089 三件套
// 共用）：next 由调用方按各任务 cron 语义确定性推导（测试可断言精确值）
void injectManagedTask(QJsonObject &doc, const char *taskId, const QString &title,
                       const QString &prompt, const QString &expression,
                       const QDateTime &next, const QString &nowIso)
{
    QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
    QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
    tasks.insert(QString::fromLatin1(taskId), QJsonObject{
        {QLatin1String("record"),
         QJsonObject{{QLatin1String("id"), QString::fromLatin1(taskId)},
                      {QLatin1String("kind"), QStringLiteral("cron")},
                      {QLatin1String("title"), title},
                      {QLatin1String("prompt"), prompt},
                      {QLatin1String("expression"), expression},
                      {QLatin1String("timeZone"), QStringLiteral("Asia/Shanghai")},
                      {QLatin1String("scheduledAt"),
                       next.toUTC().toString(QStringLiteral("yyyy-MM-dd'T'hh:mm:ss.zzzZ"))}}},
        {QLatin1String("target"), managedTaskTarget()},
        {QLatin1String("status"), QStringLiteral("active")},
        {QLatin1String("involvedSessionIds"), QJsonArray{}},
        {QLatin1String("createdAt"), nowIso},
        {QLatin1String("updatedAt"), nowIso},
        {QLatin1String("deliveryHistory"),
         QJsonObject{{QLatin1String("records"), QJsonArray{}},
                      {QLatin1String("earlierRecordsUnavailable"), false},
                      {QLatin1String("earlierRecordsPruned"), false}}}});
    tables.insert(QLatin1String("tasks"), tasks);
    doc.insert(QLatin1String("tables"), tables);
}

// 下一整点（全天每小时任务的 scheduledAt 推导）
QDateTime nextHourBoundary(const QDateTime &now)
{
    QDateTime next = now;
    next.setTime(QTime(now.time().hour(), 0, 0, 0));
    return next.addSecs(3600);
}

// 下一个 04:00（本机时区口径=Asia/Shanghai；已过今天 4 点则明天 4 点）
QDateTime nextDailyFour(const QDateTime &now)
{
    QDateTime next = now;
    next.setTime(QTime(4, 0, 0, 0));
    if (!next.isValid() || next <= now)
        next = next.addDays(1);
    return next;
}

bool taskExists(const QJsonObject &doc, const char *taskId)
{
    return doc.value(QLatin1String("tables"))
        .toObject()
        .value(QLatin1String("tasks"))
        .toObject()
        .contains(QString::fromLatin1(taskId));
}

void removeTask(QJsonObject &doc, const char *taskId)
{
    QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
    QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
    tasks.remove(QString::fromLatin1(taskId));
    tables.insert(QLatin1String("tasks"), tasks);
    doc.insert(QLatin1String("tables"), tables);
}

bool validScheduleDoc(const QJsonObject &doc)
{
    return !doc.value(QLatin1String("unit"))
                .toObject()
                .value(QLatin1String("name"))
                .toString()
                .isEmpty();
}

// ---- 托管定时任务预置/同步（T-083 种日报 + T-089 三件套） ----
// 官方调度子系统（schedule domain v2，storages/schedule.json）：cron 五字段
// + 显式时区，到期投递为会话内普通消息（用户可在桌面端「自动化任务」页
// 查看/改期/暂停）。种子只落空表（用户已有任务跟随用户）；已种任务走版本化
// 升级与增量同步（P2-2 逐字比对；标记文件防复活）；桌面端运行中跳过
//（其内存注册表随后落盘会覆盖本次改写，同工作区预置的理由）
// 实现体在匿名命名空间外（MSVC：成员函数禁止定义于无名命名空间）

} // namespace

bool DshProvision::injectDefaultSchedules(QJsonObject &doc, bool todoAutoManage,
                                          const QDateTime &now)
{
    if (!validScheduleDoc(doc))
        return false;
    QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
    if (!tables.value(QLatin1String("tasks")).toObject().isEmpty())
        return false; // 用户已有定时任务：跟随用户（种子只落空表）
    const QString nowIso = now.toUTC().toString(Qt::ISODateWithMs);
    injectManagedTask(doc, kDigestTaskId, QStringLiteral("GoodyBox 日报定时归纳"),
                      schedulePromptVersions().last(), QLatin1String(kDigestExpression),
                      nextHourBoundary(now), nowIso);
    injectManagedTask(doc, kMonthlyProbeTaskId, QStringLiteral("GoodyBox 月报探查"),
                      monthlyProbePromptText(), QStringLiteral("0 4 * * *"),
                      nextDailyFour(now), nowIso);
    if (todoAutoManage)
        injectManagedTask(doc, kTodoAutoManageTaskId,
                          QStringLiteral("GoodyBox 待办自动管理"),
                          todoAutoManagePromptText(), QLatin1String(kDigestExpression),
                          nextHourBoundary(now), nowIso);
    return true;
}

bool DshProvision::syncScheduledTasks(QJsonObject &doc, bool todoAutoManage,
                                      bool monthlySeeded, const QString &nowIso)
{
    if (!validScheduleDoc(doc))
        return false;
    bool changed = upgradeManagedDigestTask(doc, nowIso); // 幂等版本化升级
    // 待办自动管理同样版本化升级（T-095：25 字 → 标题 ≤10 字 + desc 口径）
    changed = upgradeManagedTodoTask(doc, nowIso) || changed;
    // 月报探查同款版本化升级（T-098：新建会话关联默认工作区 + 跑完删会话）
    changed = upgradeManagedMonthlyProbe(doc, nowIso) || changed;
    // 月报探查：首次注入；已种过且任务不在 = 用户删过 → 不复活
    if (!taskExists(doc, kMonthlyProbeTaskId) && !monthlySeeded) {
        injectManagedTask(doc, kMonthlyProbeTaskId, QStringLiteral("GoodyBox 月报探查"),
                          monthlyProbePromptText(), QStringLiteral("0 4 * * *"),
                          nextDailyFour(QDateTime::currentDateTime()),
                          QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
        changed = true;
    }
    // 待办自动管理：开关为唯一权威（开=在、关=无；桌面端内删除以开关为准）
    const bool todoExists = taskExists(doc, kTodoAutoManageTaskId);
    if (todoAutoManage && !todoExists) {
        injectManagedTask(doc, kTodoAutoManageTaskId,
                          QStringLiteral("GoodyBox 待办自动管理"),
                          todoAutoManagePromptText(), QLatin1String(kDigestExpression),
                          nextHourBoundary(QDateTime::currentDateTime()),
                          QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
        changed = true;
    } else if (!todoAutoManage && todoExists) {
        removeTask(doc, kTodoAutoManageTaskId);
        changed = true;
    }
    return changed;
}

void DshProvision::ensureScheduledTasksOnDisk(bool todoAutoManage)
{
    if (DshProvision::dshWebRunning() || DshProvision::dshDesktopRunning())
        return; // DSH 宿主运行中（网页 sidecar 或桌面端）：其内存注册表随后
                // 落盘会覆盖本次改写，下次再补
    const QString path = scheduleRegistryPath();
    const QString seededMarker =
        Paths::digestDir() + QStringLiteral("/dsh-schedule.seeded");
    const QString monthlyMarker =
        Paths::digestDir() + QStringLiteral("/dsh-schedule.monthly.seeded");
    QFile f(path);
    QJsonObject rootObj;
    bool haveDoc = false;
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        rootObj = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        haveDoc = !rootObj.isEmpty();
    }
    if (!haveDoc)
        rootObj = DshProvision::scheduleRegistrySkeleton();

    bool changed = false;
    bool monthlyInjected = false;
    if (!QFileInfo::exists(seededMarker)) {
        // 未种过 → 种子路径（空表注入三件套）
        changed = injectDefaultSchedules(rootObj, todoAutoManage,
                                         QDateTime::currentDateTime());
        if (changed) {
            monthlyInjected = true;
            QFile markerFile(seededMarker);
            if (markerFile.open(QIODevice::WriteOnly))
                markerFile.close();
            qInfo("DshModule: 托管定时任务已预置（记录/月报探查%s）",
                  todoAutoManage ? "/待办自动管理" : "");
        }
    } else {
        // 已种过 → 增量同步（日报版本化升级 + 月报首注 + 待办开关增删）
        changed = syncScheduledTasks(rootObj, todoAutoManage,
                                     QFileInfo::exists(monthlyMarker),
                                     QDateTime::currentDateTimeUtc()
                                         .toString(Qt::ISODateWithMs));
        if (changed && !QFileInfo::exists(monthlyMarker)
            && taskExists(rootObj, kMonthlyProbeTaskId))
            monthlyInjected = true;
    }
    if (!changed)
        return;
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(rootObj).toJson(QJsonDocument::Compact));
        if (monthlyInjected) {
            QFile m(monthlyMarker);
            if (m.open(QIODevice::WriteOnly))
                m.close();
        }
        qInfo("DshModule: 托管定时任务 schedule.json 已同步");
    }
}

QString DshProvision::agentsBaseline() { return agentsBaselineText(); }

QString DshProvision::agentsManagedMark() { return kManagedMark(); }

QString DshProvision::schedulePrompt() { return schedulePromptVersions().last(); }

QString DshProvision::monthlyProbePrompt() { return monthlyProbePromptText(); }

QString DshProvision::todoAutoManagePrompt() { return todoAutoManagePromptText(); }

QString DshProvision::todoAutoManagePromptLegacy() { return todoPromptVersions().first(); }

QString DshProvision::schedulePromptLegacy() { return schedulePromptVersions().first(); }

// 桌面端是否在跑：进程名快照（tlhelp32，毫秒级一次性；预置路径各一次 +
// T-089 保活看门狗 60s 周期——快照量级与既有先例同源，不构成主线程红线问题）
bool DshProvision::dshDesktopRunning()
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

// ---- T-093 批注：安装位严判检测与退出连带收口（实现见 DshProvision.h 注释）----

#ifdef Q_OS_WIN
namespace {

// 同名映像的全部 PID（tlhelp32 一次性）
QVector<quint32> pidsOfImage(const QString &imageName)
{
    QVector<quint32> pids;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return pids;
    PROCESSENTRY32W entry;
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snap, &entry)) {
        do {
            if (QString::fromWCharArray(entry.szExeFile).compare(imageName,
                                                                 Qt::CaseInsensitive)
                == 0)
                pids.append(entry.th32ProcessID);
        } while (Process32NextW(snap, &entry));
    }
    CloseHandle(snap);
    return pids;
}

// 进程可执行文件完整路径（读不到 = 空串；宁漏勿错杀的调用方自行跳过）
QString processImagePath(quint32 pid)
{
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h || h == INVALID_HANDLE_VALUE)
        return QString();
    WCHAR path[MAX_PATH] = {};
    DWORD len = MAX_PATH;
    QString out;
    if (QueryFullProcessImageNameW(h, 0, path, &len))
        out = QString::fromWCharArray(path);
    CloseHandle(h);
    return out;
}

// 安装位严判 PID：映像名匹配且完整路径 == expectedPath（正反斜杠归一后比对）
QVector<quint32> pidsOfImageAtPath(const QString &imageName, const QString &expectedPath)
{
    const QString expect = QDir::fromNativeSeparators(expectedPath);
    QVector<quint32> hit;
    const QVector<quint32> all = pidsOfImage(imageName);
    for (quint32 pid : all) {
        const QString path = processImagePath(pid);
        if (!path.isEmpty()
            && QDir::fromNativeSeparators(path).compare(expect, Qt::CaseInsensitive) == 0)
            hit.append(pid);
    }
    return hit;
}

// 命令行含指定子串的 PID（node 无窗口无路径可比对，按命令行认亲——P-075
// 「杀不死子进程=有母体在 respawn」的镜像应用：先认出母体）。WMI 经
// PowerShell 一次性查询，退出路径调用秒级可接受
QVector<quint32> pidsOfImageWithCmdline(const QString &imageName, const QString &cmdSubstr)
{
    QVector<quint32> pids;
    QProcess proc;
    proc.start(QStringLiteral("powershell.exe"),
               {QStringLiteral("-NoProfile"), QStringLiteral("-Command"),
                QStringLiteral("Get-CimInstance Win32_Process | "
                               "Where-Object { $_.Name -eq 'node.exe' } | "
                               "ForEach-Object { \"$($_.ProcessId)|$($_.Name)|"
                               "$($_.CommandLine)\" }")});
    if (!proc.waitForFinished(8000))
        return pids;
    const QString expect = QDir::fromNativeSeparators(cmdSubstr);
    const QStringList lines =
        QString::fromUtf8(proc.readAllStandardOutput())
            .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &lineRaw : lines) {
        const QStringList seg = lineRaw.trimmed().split(QLatin1Char('|'));
        if (seg.size() < 3)
            continue;
        bool numOk = false;
        const quint32 pid = seg.at(0).toUInt(&numOk);
        if (!numOk || seg.at(1).compare(imageName, Qt::CaseInsensitive) != 0)
            continue;
        if (QDir::fromNativeSeparators(seg.mid(2).join(QLatin1Char('|')))
                .contains(expect, Qt::CaseInsensitive))
            pids.append(pid);
    }
    return pids;
}

} // namespace
#endif

// 我们安装位的桌面端是否在跑（路径严判；任意同名实例不算——口径见头文件）
bool DshProvision::ourDesktopRunning()
{
#ifdef Q_OS_WIN
    const QString exe = dshDesktopExePath(
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    return !pidsOfImageAtPath(QStringLiteral("DeepSeek Harness.exe"), exe).isEmpty();
#else
    return false;
#endif
}

// 退出我们安装位的桌面端 + 连带收口（taskkill 优雅 → 宽限轮询 → /F；
// node/mcp-server 按引用关系认亲，只杀自家的——口径见头文件注释）
void DshProvision::shutdownOurDesktop(const QString &mcpServerPath)
{
#ifdef Q_OS_WIN
    const QString harness = QStringLiteral("DeepSeek Harness.exe");
    auto killPids = [](const QVector<quint32> &pids, bool force) {
        for (quint32 pid : pids) {
            QStringList args { QStringLiteral("/PID"), QString::number(pid) };
            if (force)
                args << QStringLiteral("/F");
            QProcess::startDetached(QStringLiteral("taskkill"), args);
        }
    };

    // 1) 桌面端：优雅（WM_CLOSE，Electron 收窗即退则体面收场）→ 宽限轮询 →
    //    残存者 /F。总时长钳在 ~2.5s（应用退出路径不宜拖沓）
    QVector<quint32> pids = pidsOfImageAtPath(harness, dshDesktopExePath(
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)));
    if (!pids.isEmpty()) {
        killPids(pids, false);
        for (int waited = 0; waited < 2000; waited += 200) {
            QThread::msleep(200);
            if (pidsOfImageAtPath(harness, dshDesktopExePath(
                    QStandardPaths::writableLocation(
                        QStandardPaths::GenericDataLocation))).isEmpty()) {
                pids.clear();
                break;
            }
        }
        if (!pids.isEmpty())
            killPids(pids, true);
    }
    // 2) node 残留（命令行引用我们 mcp-server 的才是自家复活母体，P-075）
    killPids(pidsOfImageWithCmdline(QStringLiteral("node.exe"), mcpServerPath), true);
    // 3) 我们的 mcp-server 本体收口
    killPids(pidsOfImageAtPath(QStringLiteral("goodybox_mcp_server.exe"), mcpServerPath),
             true);
#else
    Q_UNUSED(mcpServerPath);
#endif
}

// ---- T-104 网页 DSH（sidecar 宿主；口径见头文件）----

// tools/ 运行时定位：优先 <appDir>/tools（Phase 3 bundle 化后即命中），
// 回退 <appDir>/../../tools（开发实例 build/Release 与 tools 同仓库层）
static QString toolsRuntimePath(const QString &relative)
{
    const QString appDir = QCoreApplication::applicationDirPath();
    for (const QString &base : { appDir + QStringLiteral("/tools"),
                                 appDir + QStringLiteral("/../../tools") }) {
        const QString p = QDir::cleanPath(base + QLatin1Char('/') + relative);
        if (QFileInfo::exists(p))
            return p;
    }
    return QString();
}

QString DshProvision::webDshNodeExe()
{
    return toolsRuntimePath(QStringLiteral("/node/current/node.exe"));
}

QString DshProvision::webDshBinJs()
{
    return toolsRuntimePath(QStringLiteral(
        "/dsh/node_modules/@deepseek-ai/dsh/lib/bin.js"));
}

// 我们 tools 树的 node sidecar 是否在跑（node.exe 快照 + 完整路径认亲——
// 系统/其他应用的 node 一律不算，防误判在跑而跳过拉起）
bool DshProvision::dshWebRunning()
{
#ifdef Q_OS_WIN
    const QString node = webDshNodeExe();
    return !node.isEmpty()
           && !pidsOfImageAtPath(QStringLiteral("node.exe"), node).isEmpty();
#else
    return false;
#endif
}

// 退出我们 tools 树的 sidecar 与其 mcp-server。node 无窗口无优雅通道，
// taskkill 优雅段是空转 → 直接 /F（dsh 存储走 atomic-write，强杀安全）；
// 先杀 sidecar（mcp-manager 母体，P-075：母体不杀 server 白杀）再收口
// mcp-server 本体
void DshProvision::shutdownOurWebDsh(const QString &mcpServerPath)
{
#ifdef Q_OS_WIN
    auto killPids = [](const QVector<quint32> &pids) {
        for (quint32 pid : pids) {
            QProcess::startDetached(QStringLiteral("taskkill"),
                                    { QStringLiteral("/PID"),
                                      QString::number(pid),
                                      QStringLiteral("/F") });
        }
    };
    const QString node = webDshNodeExe();
    if (!node.isEmpty())
        killPids(pidsOfImageAtPath(QStringLiteral("node.exe"), node));
    // 命令行引用我们 mcp-server 的 node 残留（自家复活母体，P-075）
    killPids(pidsOfImageWithCmdline(QStringLiteral("node.exe"), mcpServerPath));
    killPids(pidsOfImageAtPath(QStringLiteral("goodybox_mcp_server.exe"), mcpServerPath));
#else
    Q_UNUSED(mcpServerPath);
#endif
}

// MCP patch 的 mcp-manager 条目文本（command 随当前 exe 形态生成）。
// 全新写入与追加两条路径共用本函数，生成文本必须逐字符一致（批 6 去重）
QString DshProvision::mcpPatchEntry(const QString &exePath)
{
    return QStringLiteral("- id: mcp-manager\n  config:\n    servers:\n"
                          "      goodybox:\n        transport: stdio\n"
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

    // scheduledAt = 下一整点（T-089 起全天每小时 0 * * * *，无窗口钳制）
    QDateTime next = now;
    next.setTime(QTime(now.time().hour(), 0, 0, 0));
    next = next.addSecs(3600);
    tasks.insert(QString::fromLatin1(kDigestTaskId), QJsonObject{
        {QLatin1String("record"),
         QJsonObject{{QLatin1String("id"), QString::fromLatin1(kDigestTaskId)},
                      {QLatin1String("kind"), QStringLiteral("cron")},
                      {QLatin1String("title"), QStringLiteral("GoodyBox 日报定时归纳")},
                      {QLatin1String("prompt"), schedulePromptVersions().last()},
                      {QLatin1String("expression"), QLatin1String(kDigestExpression)},
                      {QLatin1String("timeZone"), QStringLiteral("Asia/Shanghai")},
                      {QLatin1String("scheduledAt"),
                       next.toUTC().toString(QStringLiteral("yyyy-MM-dd'T'hh:mm:ss.zzzZ"))}}},
        {QLatin1String("target"), managedTaskTarget()},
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
    const QString taskId = QString::fromLatin1(kDigestTaskId);
    if (!tasks.contains(taskId))
        return false; // 任务不存在（用户删过）：跟随用户，不复活
    QJsonObject entry = tasks.value(taskId).toObject();
    QJsonObject record = entry.value(QLatin1String("record")).toObject();
    const QString prompt = record.value(QLatin1String("prompt")).toString();
    // 只升级与已知旧版逐字相等的托管任务；其余一律视为用户改造，不动
    const bool knownOld = std::any_of(versions.cbegin(), versions.cend() - 1,
                                      [&prompt](const QString &v) { return v == prompt; });
    bool changed = false;
    if (knownOld) {
        // prompt + 触发表达式一并升级（T-089：全天窗口是产品行为变更，
        // 托管任务的 expression 属托管字段——只改过 expression 未动 prompt
        // 的用户随升级回到全天，改过 prompt 的不受影响）
        record.insert(QLatin1String("prompt"), versions.last());
        record.insert(QLatin1String("title"), QStringLiteral("GoodyBox 日报定时归纳"));
        record.insert(QLatin1String("expression"), QLatin1String(kDigestExpression));
        changed = true;
    } else if (prompt == versions.last()) {
        // prompt 已最新：只补表达式产品升级（旧种子 0 9-21 → 全天）
        if (record.value(QLatin1String("expression")).toString()
            != QLatin1String(kDigestExpression)) {
            record.insert(QLatin1String("expression"), QLatin1String(kDigestExpression));
            changed = true;
        }
    } else {
        return false; // 用户改造：不动
    }
    // T-099：target 同属托管字段——历史种子 new_once / 首跑后被桌面端钉死
    // 的 session 一律升到 new（每次投递新建会话）；prompt 认不出（用户改造）
    // 时 target 一并跟随不动，托管身份以 prompt 逐字为准。T-100 追加：升级
    // 时同步清空 involvedSessionIds（钉死旧会话的残留引用；new 语义下投递
    // 会话不入册，桌面端随后自行维护）
    if (entry.value(QLatin1String("target")).toObject()
            .value(QLatin1String("kind")).toString() != QLatin1String("new")) {
        entry.insert(QLatin1String("target"), managedTaskTarget());
        entry.insert(QLatin1String("involvedSessionIds"), QJsonArray{});
        changed = true;
    }
    if (!changed)
        return false;
    entry.insert(QLatin1String("record"), record);
    entry.insert(QLatin1String("updatedAt"), nowIso);
    tasks.insert(taskId, entry);
    tables.insert(QLatin1String("tasks"), tasks);
    doc.insert(QLatin1String("tables"), tables);
    return true;
}

// 待办自动管理任务的版本化升级（T-095：25 字 → 标题 ≤10 字 + desc 简介口径；
// 语义同 upgradeManagedDigestTask 的 prompt-only 版：只升级与已知旧版逐字
// 相等的托管任务，用户改造/已最新/任务不存在（用户删过）→ 不动）
bool DshProvision::upgradeManagedTodoTask(QJsonObject &doc, const QString &nowIso)
{
    const QStringList &versions = todoPromptVersions();
    if (versions.size() < 2)
        return false; // 无历史版本即无可升级
    QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
    QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
    const QString taskId = QString::fromLatin1(kTodoAutoManageTaskId);
    if (!tasks.contains(taskId))
        return false; // 任务不存在（用户删过）：跟随用户，不复活
    QJsonObject entry = tasks.value(taskId).toObject();
    QJsonObject record = entry.value(QLatin1String("record")).toObject();
    const QString prompt = record.value(QLatin1String("prompt")).toString();
    const bool knownOld = std::any_of(versions.cbegin(), versions.cend() - 1,
                                      [&prompt](const QString &v) { return v == prompt; });
    if (!knownOld && prompt != versions.last())
        return false; // 已是最新版或用户改造：不动
    bool changed = false;
    if (knownOld) {
        record.insert(QLatin1String("prompt"), versions.last());
        record.insert(QLatin1String("title"), QStringLiteral("GoodyBox 待办自动管理"));
        changed = true;
    }
    // T-099：target 同属托管字段（语义见 upgradeManagedDigestTask）——
    // new_once / 被钉死的 session 一律升到 new；用户改造不动。T-100 追加：
    // 升级时同步清空 involvedSessionIds（钉死旧会话残留引用）
    if (entry.value(QLatin1String("target")).toObject()
            .value(QLatin1String("kind")).toString() != QLatin1String("new")) {
        entry.insert(QLatin1String("target"), managedTaskTarget());
        entry.insert(QLatin1String("involvedSessionIds"), QJsonArray{});
        changed = true;
    }
    if (!changed)
        return false;
    entry.insert(QLatin1String("record"), record);
    entry.insert(QLatin1String("updatedAt"), nowIso);
    tasks.insert(taskId, entry);
    tables.insert(QLatin1String("tasks"), tasks);
    doc.insert(QLatin1String("tables"), tables);
    return true;
}

// 月报探查任务版本化升级（T-098：机制同 upgradeManagedTodoTask 的
// prompt-only 版——与已知旧版逐字相等才升到最新，用户改造/已最新/任务
// 不存在（用户删过）→ 不动）
bool DshProvision::upgradeManagedMonthlyProbe(QJsonObject &doc, const QString &nowIso)
{
    const QStringList &versions = monthlyProbePromptVersions();
    if (versions.size() < 2)
        return false; // 无历史版本即无可升级
    QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
    QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
    const QString taskId = QString::fromLatin1(kMonthlyProbeTaskId);
    if (!tasks.contains(taskId))
        return false; // 任务不存在（用户删过）：跟随用户，不复活
    QJsonObject entry = tasks.value(taskId).toObject();
    QJsonObject record = entry.value(QLatin1String("record")).toObject();
    const QString prompt = record.value(QLatin1String("prompt")).toString();
    const bool knownOld = std::any_of(versions.cbegin(), versions.cend() - 1,
                                      [&prompt](const QString &v) { return v == prompt; });
    if (!knownOld && prompt != versions.last())
        return false; // 已是最新版或用户改造：不动
    bool changed = false;
    if (knownOld) {
        record.insert(QLatin1String("prompt"), versions.last());
        record.insert(QLatin1String("title"), QStringLiteral("GoodyBox 月报探查"));
        changed = true;
    }
    // T-099：target 同属托管字段（语义见 upgradeManagedDigestTask）——
    // new_once / 被钉死的 session 一律升到 new；用户改造不动。T-100 追加：
    // 升级时同步清空 involvedSessionIds（钉死旧会话残留引用）
    if (entry.value(QLatin1String("target")).toObject()
            .value(QLatin1String("kind")).toString() != QLatin1String("new")) {
        entry.insert(QLatin1String("target"), managedTaskTarget());
        entry.insert(QLatin1String("involvedSessionIds"), QJsonArray{});
        changed = true;
    }
    if (!changed)
        return false;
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
    const QString patchPath = webPatchPath();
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
            // 条目在但 exe 路径过时（安装形态/目录变化）→ 更新 command 行
            QString updated = existing;
            const QRegularExpression re(
                QStringLiteral("(command: \")([^\"]*goodybox_mcp_server\\.exe)(\")"));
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
            agentsManaged = text.contains(kManagedMark()); // T-101 起无旧标记兼容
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

    // 5) 托管定时任务预置/同步（T-083 种日报 → T-089 三件套：记录/月报探查/
    //    待办自动管理，开关经 Settings 即时同步）
    ensureScheduledTasksOnDisk(Settings::instance().dshTodoAutoManage());
}

} // namespace goodybox
