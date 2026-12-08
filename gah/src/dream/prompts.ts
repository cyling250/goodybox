// ============================================================
// 做梦提示词（T-127 批 4，蓝图逐字）：计划阶段（只读）产出带证据的修改
// 计划；执行阶段（只写 memory/）按已校验计划改记忆。思想来源：Anthropic
//《The components of agent memory》——记忆是对「未来还会用到什么」的预测。
// ============================================================

export const PLAN_PROMPT =
  "【做梦 · 记忆整备——计划阶段（只读）】\n" +
  "现在是离线时段，你在整理自己的记忆。下面是一段你此前工作的原始转录（可能包含多次唤醒或对话）。\n" +
  "请对照转录检查并改进记忆，产出一个「修改计划」。本阶段只读：不要写任何文件。\n\n" +
  "记忆是对「未来还会用到什么」的预测。值得长期保留：用户的偏好与长期约束；用户做过的重要决定；\n" +
  "验证过的做事规则（附上你是怎么知道它成立的）；犯过的错及其纠正；尚未了结的事项。\n" +
  "不值得保留：随时能从工具或域数据重新读到的状态；过程性细节；一次性流水。\n\n" +
  "逐项检查：\n" +
  "1) 校对——转录证据与现有记忆冲突：记忆写错了、已经过时、或当初只是口头宣称而转录里并没有\n" +
  "   相应的工具调用或落盘证据。记入 corrected。\n" +
  "2) 提炼——转录里值得长期保留、而记忆里还没有的内容。记入 added。\n" +
  "3) 归档——只该留在主题文件里的细节、已过期或纯过程的条目。记入 archived（移入 memory/archive/）。\n" +
  "   MEMORY.md 应保持为索引：一行一条指向主题文件，不放状态快照。\n" +
  "4) 悬而未决——你自己判断不了、需要用户拍板的事。记入 unresolved。\n\n" +
  "证据规则（硬约束）：corrected / added / unresolved 的每一条都必须带 evidence——从下方转录里\n" +
  "【逐字】摘录的一句原文，不改写、不概括。摘不出原文的条目不要写进计划：代码会逐条核对摘录是否\n" +
  "真的出现在转录里，对不上的条目会被丢弃。宁可少记，不可错记。\n\n" +
  "只输出一个 JSON 代码块，不要其他文字：\n" +
  '{ "corrected": [{"note":"memory/文件.md","before":"原记述","after":"改正后","evidence":"逐字原文"}],\n' +
  '  "added":     [{"note":"memory/文件.md","summary":"要记什么","evidence":"逐字原文"}],\n' +
  '  "archived":  [{"note":"memory/文件.md","reason":"为何归档"}],\n' +
  '  "unresolved":[{"question":"要问用户什么","evidence":"逐字原文"}] }\n' +
  "没有内容的数组写 []。现有记忆索引（MEMORY.md）已在系统提示里；主题文件用 fs 工具按需读取。\n\n";

/** 后接「转录时段」说明与转录正文 */
export function planUserText(planPrompt: string, chunkText: string, fromMs: number, toMs: number): string {
  const fmt = (ms: number): string => {
    const d = new Date(ms);
    const pad = (n: number) => String(n).padStart(2, "0");
    return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}`;
  };
  return (
    `${planPrompt}【转录时段】${fmt(fromMs)} ～ ${fmt(toMs)}（按原始转录时间排序，截断处以…标示）\n\n` +
    "【转录正文】\n" +
    chunkText
  );
}

export const APPLY_PROMPT =
  "【做梦 · 记忆整备——执行阶段】\n" +
  "按下面的「已校验计划」修改记忆文件。只能写 memory/ 目录；不删除任何内容，归档一律剪切式移入\n" +
  "memory/archive/。\n" +
  "- corrected：把 note 文件里的 before 改为 after；\n" +
  "- added：写进 note 文件（已有对应小节就并入，不重复建文件），需要时在 MEMORY.md 加一行索引；\n" +
  "- archived：移入 memory/archive/ 并更新 MEMORY.md 索引。\n" +
  "约束：MEMORY.md 保持为索引，不超过 200 行；每行一条，细节放主题文件。\n" +
  '完成后只回复一个 JSON 代码块：{"applied":["做了什么"],"skipped":[{"note":"…","why":"…"}]}\n\n';

/** 执行阶段用户正文：提示词 + 已校验计划 JSON */
export function applyUserText(applyPrompt: string, planJson: string): string {
  return `${applyPrompt}【已校验计划】\n${planJson}`;
}
