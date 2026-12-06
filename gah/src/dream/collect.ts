// ============================================================
// 转录收集与切块（T-127 批 4 做梦 v1）：主时间线 session.jsonl + 对话
// chat.jsonl 与 chat/archive/*.jsonl——只取 message 行与 run-failed meta；
// 不取 session-compacted 检查点（摘要不是证据）与 autolog（定时任务转录
// 是流水，无记忆价值）。游标回看 10 分钟重叠。逐行渲染按角色截断
//（用户 600 / 管家 800 / 工具入参 300 / 工具结果 200 字符），按行累积到
// 2 万字符切块、不跨行切。纯函数优先，方便单测。
// ============================================================

import { existsSync, readFileSync, readdirSync } from "node:fs";
import path from "node:path";
import { chatPaths } from "../session/episodes.ts";

/** 游标回看重叠（蓝图批 4）：上次切块边界附近的行重进视野，防边界丢行 */
export const OVERLAP_MS = 10 * 60_000;

/** 逐行渲染截断上限（字符） */
export const RENDER_CAPS = {
  user: 600,
  assistant: 800,
  toolCallArgs: 300,
  toolResult: 200,
} as const;

/** 单块目标字符数（按行累积，不跨行切） */
export const CHUNK_CAP_CHARS = 20_000;

export interface DreamRow {
  tsMs: number;
  /** 渲染后的单行转录（含时间头） */
  text: string;
}

export interface DreamChunk {
  index: number;
  text: string;
  /** 块内最小/最大行时刻（转录时段头与游标推进依据） */
  startTsMs: number;
  endTsMs: number;
}

/** 本地 HH:mm 时间头 */
function hhmm(tsMs: number): string {
  const d = new Date(tsMs);
  const pad = (n: number) => String(n).padStart(2, "0");
  return `${pad(d.getHours())}:${pad(d.getMinutes())}`;
}

const clip = (text: string, cap: number): string =>
  text.length > cap ? text.slice(0, cap) + "…" : text;

/** 一条 ChatMessage → 转录行（可多行：assistant 的工具调用逐条展开） */
export function renderMessage(tsMs: number, msg: {
  role: string;
  content: string | null;
  tool_calls?: Array<{ function: { name: string; arguments: string } }>;
  name?: string;
}): string[] {
  const head = `[${hhmm(tsMs)}]`;
  const lines: string[] = [];
  if (msg.role === "user") {
    lines.push(`${head} user: ${clip(msg.content ?? "", RENDER_CAPS.user)}`);
  } else if (msg.role === "assistant") {
    for (const c of msg.tool_calls ?? []) {
      lines.push(`${head} 管家调用 ${c.function.name}：${clip(c.function.arguments, RENDER_CAPS.toolCallArgs)}`);
    }
    if (msg.content) lines.push(`${head} 管家: ${clip(msg.content, RENDER_CAPS.assistant)}`);
  } else if (msg.role === "tool") {
    lines.push(`${head} 工具结果（${msg.name ?? "tool"}）：${clip(msg.content ?? "", RENDER_CAPS.toolResult)}`);
  } else if (msg.role === "system") {
    // 系统提示不进转录（稳定前缀非事件，无记忆价值）
  }
  return lines;
}

interface JsonlLine {
  type?: string;
  tsMs?: number;
  message?: { role?: string; content?: string | null; tool_calls?: unknown; name?: string };
  meta?: { event?: string; runId?: string; error?: string };
}

/** 读一个 JSONL 转录文件 → 行（坏行跳过；强杀撕裂尾行同 inbox 容错） */
function readTranscript(file: string, sinceMs: number, out: DreamRow[]): void {
  if (!existsSync(file)) return;
  let raw: string;
  try {
    raw = readFileSync(file, "utf8");
  } catch {
    return;
  }
  for (const line of raw.split("\n")) {
    const trimmed = line.trim();
    if (!trimmed) continue;
    let o: JsonlLine;
    try {
      o = JSON.parse(trimmed) as JsonlLine;
    } catch {
      continue;
    }
    const tsMs = typeof o.tsMs === "number" ? o.tsMs : 0;
    if (tsMs <= sinceMs) continue; // 游标重叠窗之外
    if (o.type === "message" && o.message && typeof o.message.role === "string") {
      for (const text of renderMessage(tsMs, o.message as Parameters<typeof renderMessage>[1])) {
        out.push({ tsMs, text });
      }
    } else if (o.type === "meta" && o.meta?.event === "run-failed") {
      // 失败也是证据（错误/重试/坑），成功 run-finished 无记忆价值不取
      out.push({
        tsMs,
        text: `[${hhmm(tsMs)}] run-failed（${(o.meta.runId ?? "").slice(0, 8)}）：${clip(String(o.meta.error ?? ""), 200)}`,
      });
    }
    // session-compacted 检查点不取：摘要是浓缩产物不是原始证据
  }
}

/**
 * 收集待消化转录行（时刻升序）：session.jsonl + chat.jsonl + chat/archive/*。
 * sinceMs = cursorTsMs − OVERLAP_MS（由调用方传入，这里只按行时刻过滤）。
 */
export function collectDreamRows(home: string, cursorTsMs: number): DreamRow[] {
  const sinceMs = cursorTsMs - OVERLAP_MS;
  const rows: DreamRow[] = [];
  readTranscript(path.join(home, "session.jsonl"), sinceMs, rows);
  const { chatPath, archiveDir } = chatPaths(home);
  readTranscript(chatPath, sinceMs, rows);
  if (existsSync(archiveDir)) {
    let names: string[] = [];
    try {
      names = readdirSync(archiveDir).filter((f) => f.endsWith(".jsonl")).sort();
    } catch {
      names = [];
    }
    for (const name of names) readTranscript(path.join(archiveDir, name), sinceMs, rows);
  }
  rows.sort((a, b) => a.tsMs - b.tsMs);
  return rows;
}

/** 按行累积切块（≤CHUNK_CAP_CHARS，不跨行切）；空输入 → 空数组 */
export function chunkRows(rows: DreamRow[], capChars = CHUNK_CAP_CHARS): DreamChunk[] {
  const chunks: DreamChunk[] = [];
  let cur: DreamRow[] = [];
  let curChars = 0;
  const flush = (): void => {
    if (cur.length === 0) return;
    chunks.push({
      index: chunks.length,
      text: cur.map((r) => r.text).join("\n"),
      startTsMs: cur[0].tsMs,
      endTsMs: cur[cur.length - 1].tsMs,
    });
    cur = [];
    curChars = 0;
  };
  for (const row of rows) {
    // 单行超上限独立成块（极端长行不无限聚合）
    if (curChars > 0 && curChars + row.text.length + 1 > capChars) flush();
    cur.push(row);
    curChars += row.text.length + 1;
    if (curChars >= capChars) flush();
  }
  flush();
  return chunks;
}

/** 调度判定用：待消化字符量（>0 即有积压） */
export function dreamBacklogChars(home: string, cursorTsMs: number): number {
  return collectDreamRows(home, cursorTsMs).reduce((sum, r) => sum + r.text.length + 1, 0);
}
