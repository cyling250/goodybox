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

/** 主动闸阈值（T-127 批 1-4）：工具结果进上下文前的尺寸闸（字符） */
export const PROACTIVE_GATE_CHARS = 8192;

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

export interface GateOutcome {
  content: string; // 回给模型的内容（原样 / stub / 截断）
  file: string | null; // 落盘的 spill/ 相对文件名（未落盘 = null）
}

/** 主动闸（T-127 批 1-4）：工具结果超过阈值不再原样进上下文——全文落盘
 *  spill/gate-<tag>.md，回「落盘指引+开头预览」。落盘失败则硬截断到阈值
 *  （不许原样放行，否则大结果照旧滚进历史逐轮重发，R2 滚雪球）。既有溢出
 *  兜底 spillLargeToolResults 不动，两道互补：本件管「进来之前」，那件管
 *  「没闸住且单轮超窗之后」。 */
export function gateToolResult(
  content: string,
  spillDir: string | undefined,
  tag: string,
  threshold = PROACTIVE_GATE_CHARS,
): GateOutcome {
  if (content.length <= threshold) return { content, file: null };
  const rel = `gate-${tag}.md`;
  if (spillDir) {
    try {
      mkdirSync(spillDir, { recursive: true });
      writeFileSync(path.join(spillDir, rel), content, "utf8");
      return {
        content:
          `[工具结果过大（${content.length} 字符），全文已落盘 spill/${rel}。` +
          "MCP 工具请缩小查询范围（时间窗/流/行数）；" +
          `文件可用 fs read_file 的 start_line/max_lines 分段读取 spill/${rel}。` +
          `开头：${content.slice(0, 1500)}…]`,
        file: rel,
      };
    } catch {
      // 落盘失败走下方硬截断
    }
  }
  return {
    content: `${content.slice(0, threshold)}…[工具结果超 ${threshold} 字符且落盘失败，已硬截断]`,
    file: null,
  };
}
