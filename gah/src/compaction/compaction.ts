// ============================================================
// 压缩 v1（蓝图 §2.5）：token 压力制——不猜 token，读响应自带
// usage.prompt_tokens；预测下一轮将越 0.8×(窗口−保留输出−余量 65536) 即
// 触发。触发后先落盘（注入 SAVE_PROMPT，agent 用 fs 工具把续命状态写进
// 文件记忆），再把老段浓缩为单条摘要 checkpoint、保留近 16%。数值起点照
// 抄 DSH 压缩器（0.8/16%/65536），实测后调。
// 兜底（单轮超窗→工具结果落盘 spill+截断重试）随实测需要再接。
// ============================================================

import type { ChatMessage, ChatProvider } from "../provider/types.ts";
import { executeToolCalls, type Tool } from "../loop/loop.ts";
import { sanitizeToolPairing } from "../session/sanitize.ts";

export interface CompactionConfig {
  contextTokens: number;
  thresholdRatio: number;
  retainRatio: number;
  headroomTokens: number;
  outputReserveTokens: number;
  /** 单轮模型调用超时 ms（工单批3-7）：对齐 loop 轮超时口径（构造方传
   *  config.turnTimeoutMs），防压缩轮 provider 卡流挂死串行链；缺省同 loop */
  turnTimeoutMs?: number;
}

export const DEFAULT_COMPACTION: CompactionConfig = {
  contextTokens: 131072,
  thresholdRatio: 0.8,
  retainRatio: 0.16,
  headroomTokens: 65536,
  outputReserveTokens: 8192,
  turnTimeoutMs: 120_000,
};

const SAVE_TURNS_MAX = 4;
const MSG_SERIALIZE_CAP = 4000;
const RETAIN_FLOOR = 4;

export const SAVE_PROMPT =
  "上下文即将压缩：请把继续工作所需的状态（任务/结论/待办/坑）写入工作区 " +
  "memory/ 文件（MEMORY.md 索引 + 主题文件），写完直接回复「已保存」。";

const SUMMARIZE_PROMPT =
  "把以下对话历史浓缩为一份续命摘要（≤1200 字）：保留了什么结论/决定/待办、" +
  "哪些文件与路径被写过、有什么未完成事项。只留压缩后仍需要的，删除过程性细节。\n\n" +
  "【对话历史】\n";

/** 上轮 promptTokens 触发线：0.8×(窗口−余量−输出保留) */
export function promptTokenLimit(cfg: CompactionConfig): number {
  const usable = cfg.contextTokens - cfg.headroomTokens - cfg.outputReserveTokens;
  return Math.max(4096, Math.floor(cfg.thresholdRatio * usable));
}

function serializeMessages(messages: ChatMessage[]): string {
  return messages
    .map((m) => {
      let content = m.content ?? "";
      for (const c of m.tool_calls ?? []) {
        content += `\n[调用 ${c.function.name} ${c.function.arguments.slice(0, 200)}]`;
      }
      if (m.role === "tool") content = `[${m.name ?? "tool"} 结果] ${content}`;
      if (content.length > MSG_SERIALIZE_CAP) content = content.slice(0, MSG_SERIALIZE_CAP) + "…";
      return `${m.role}: ${content}`;
    })
    .join("\n\n");
}

export interface CompactionResult {
  messages: ChatMessage[]; // 压缩后的基线（system 前缀 + checkpoint + 近期保留）
  checkpoint: string;
  saveTurns: number;
  droppedCount: number; // 被浓缩掉的条数
}

export class Compactor {
  private cfg: CompactionConfig;
  private readonly tools: Tool[];

  constructor(cfg: Partial<CompactionConfig>, tools: Tool[]) {
    this.cfg = { ...DEFAULT_COMPACTION, ...cfg };
    this.tools = tools;
  }

  /** 上下文窗口热更新（T-120 智能体设置页改 contextTokens 即时生效） */
  setContextTokens(tokens: number): void {
    if (Number.isFinite(tokens) && tokens > 0) this.cfg.contextTokens = tokens;
  }

  shouldCompact(lastRunPromptTokens: number): boolean {
    // usage.promptTokens 是整轮累计（≥末轮实际），触发略偏早可接受
    return lastRunPromptTokens > promptTokenLimit(this.cfg);
  }

  async compact(
    messages: ChatMessage[],
    provider: ChatProvider,
  ): Promise<CompactionResult> {
    // system 前缀保留在原位，不参与浓缩
    let systemEnd = 0;
    while (systemEnd < messages.length && messages[systemEnd].role === "system") {
      systemEnd++;
    }
    const systemPrefix = messages.slice(0, systemEnd);
    const body = messages.slice(systemEnd);

    const retainCount = Math.min(
      body.length,
      Math.max(RETAIN_FLOOR, Math.floor(body.length * this.cfg.retainRatio)),
    );
    // 边界不拆配对（P-107 修复）：保留侧若以 tool 开头，其发起方 assistant
    // 被切进浓缩段 → 基线带毒（悬空 tool 消息，provider 400）。回退纳入发起方
    let start = body.length - retainCount;
    while (start > 0 && body[start]?.role === "tool") start--;
    const recent = body.slice(start);
    const old = body.slice(0, start);

    if (old.length > 0) {
      // ①落盘轮：agent 先把状态写进文件记忆（工具全走 fs 围栏）
      const conversation: ChatMessage[] = [...messages, { role: "user", content: SAVE_PROMPT }];
      for (let turn = 0; turn < SAVE_TURNS_MAX; turn++) {
        // 每轮独立限时（同 loop 轮超时口径）：卡流 provider 由 AbortSignal
        // 掐断，串行链不再被压缩轮无限挂住
        const result = await provider.turn(
          conversation,
          this.tools.map((t) => t.spec),
          undefined,
          AbortSignal.timeout(this.cfg.turnTimeoutMs ?? 120_000),
        );
        conversation.push(result.message);
        const calls = result.message.tool_calls ?? [];
        if (calls.length === 0) break;
        const results = await executeToolCalls(calls, this.tools);
        for (let i = 0; i < calls.length; i++) {
          conversation.push({
            role: "tool",
            tool_call_id: calls[i].id,
            name: calls[i].function.name,
            content: results[i],
          });
        }
      }

      // ②浓缩轮：老段 → 单条摘要 checkpoint（限时同①，卡流不挂串行链）
      const summary = await provider.turn(
        [{ role: "user", content: SUMMARIZE_PROMPT + serializeMessages(old) }],
        [],
        undefined,
        AbortSignal.timeout(this.cfg.turnTimeoutMs ?? 120_000),
      );
      const checkpoint =
        summary.message.content?.trim() || "（摘要生成失败；持久状态以 memory/ 文件为准）";
      const checkpointMsg: ChatMessage = {
        role: "user",
        content:
          `[上下文压缩点]\n${checkpoint}\n` +
          "（更早的逐轮历史已浓缩为此摘要；持久状态见 memory/ 文件）",
      };
      return {
        // 基线再净化（P-107 双保险）：保证发出去/落盘的序列满足协议不变量
        messages: sanitizeToolPairing([...systemPrefix, checkpointMsg, ...recent]),
        checkpoint,
        saveTurns: 0,
        droppedCount: old.length,
      };
    }

    // 老段为空（消息量少但 token 已越线，如超长单条）：只落盘不浓缩
    return {
      messages: [...systemPrefix, ...body],
      checkpoint: "",
      saveTurns: 0,
      droppedCount: 0,
    };
  }
}
