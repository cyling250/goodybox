// ============================================================
// 历史净化器（P-107 修复）：保证发往 provider 的消息序列满足
// 「tool 消息必须紧跟声明了其 id 的 assistant(tool_calls)」协议不变量。
// 中毒来源=压缩基线的保留尾部可能从 tool 消息开头（配对被边界切开）。
// 净化在装配时执行（无害幂等），磁盘上的历史不改动。
// ============================================================

import type { ChatMessage } from "../provider/types.ts";

export function sanitizeToolPairing(messages: ChatMessage[]): ChatMessage[] {
  // 第一遍（正向）：丢弃悬空 tool 消息——必须由最近的 assistant 声明其 id；
  // user/无 tool_calls 的 assistant 终结当前工具轮
  const pass1: ChatMessage[] = [];
  let declared: Set<string> | null = null;
  for (const m of messages) {
    if (m.role === "assistant") {
      declared = m.tool_calls?.length
        ? new Set(m.tool_calls.map((c) => c.id))
        : null;
      pass1.push(m);
      continue;
    }
    if (m.role === "user") {
      declared = null;
      pass1.push(m);
      continue;
    }
    if (m.role === "tool") {
      const id = m.tool_call_id ?? "";
      if (!declared || !id || !declared.has(id)) continue; // 悬空：丢弃
      pass1.push(m);
      continue;
    }
    pass1.push(m);
  }

  // 第二遍（反向）：assistant 声明的每个调用 id 必须被紧随的 tool 块完整
  // 应答——有缺漏就摘除整组 tool_calls 与应答块，保留文本并留修复标记
  for (let i = pass1.length - 1; i >= 0; i--) {
    const m = pass1[i]!;
    if (m.role !== "assistant" || !m.tool_calls?.length) continue;
    let j = i + 1;
    const answered = new Set<string>();
    while (j < pass1.length && pass1[j]!.role === "tool") {
      answered.add(pass1[j]!.tool_call_id ?? "");
      j++;
    }
    const ids = m.tool_calls.map((c) => c.id);
    if (ids.every((id) => answered.has(id))) continue;
    const content = m.content ?? "（此处一轮工具调用记录不完整，已由修复器摘除）";
    pass1.splice(i + 1, j - (i + 1)); // 摘除不完整的应答块
    pass1[i] = { ...m, tool_calls: undefined, content };
  }
  return pass1;
}
