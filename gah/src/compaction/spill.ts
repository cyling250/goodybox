// ============================================================
// 单轮超窗 spill 兜底（架构核对 A-2 修复，蓝图 §2.5 兜底条）：单轮内
// context 溢出（常见=大工具结果撑爆窗口）→ 把大工具结果落盘 spill/ 目录、
// 原位替换为「落盘指引+开头摘要」，同轮回退重试。压缩 v1 管 run 之间，
// 本模块管 run 之内——两道互补。
// ============================================================

import { mkdirSync, writeFileSync } from "node:fs";
import path from "node:path";
import { ProviderError } from "../provider/provider.ts";
import type { ChatMessage } from "../provider/types.ts";

export const SPILL_THRESHOLD_CHARS = 16 * 1024; // 工具结果落盘阈值（字符）

/** 判定 provider 错误是否为 context 溢出（各家文案不一，宽匹配） */
export function isContextOverflow(err: unknown): boolean {
  return (
    err instanceof ProviderError &&
    err.status === 400 &&
    /context|maximum[\s\S]{0,30}length|too many tokens|too long|token limit|length limit/i.test(
      err.message,
    )
  );
}

export interface SpillOutcome {
  messages: ChatMessage[];
  spilled: string[]; // 落盘的 spill/ 相对文件名
}

/** 大工具结果落盘替换（阈值以上全落；写盘失败的单条原样保留） */
export function spillLargeToolResults(
  messages: ChatMessage[],
  spillDir: string,
  threshold = SPILL_THRESHOLD_CHARS,
): SpillOutcome {
  mkdirSync(spillDir, { recursive: true });
  const spilled: string[] = [];
  const stamp = Date.now();
  const out = messages.map((m, idx) => {
    if (m.role !== "tool" || !m.content || m.content.length <= threshold) return m;
    const rel = `spill-${stamp}-${idx}.md`;
    try {
      writeFileSync(path.join(spillDir, rel), m.content, "utf8");
    } catch {
      return m; // 写盘失败不替换（溢出重试仍会失败并如实上抛）
    }
    spilled.push(rel);
    const preview = m.content.slice(0, 300);
    return {
      ...m,
      content:
        `[工具结果过大已落盘 spill/${rel}（${m.content.length} 字符），` +
        `如需全文用 fs 工具读取 spill/${rel}。开头：${preview}…]`,
    };
  });
  return { messages: out, spilled };
}
