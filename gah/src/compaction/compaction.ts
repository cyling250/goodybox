// ============================================================
// 压缩 v1（蓝图 §2.5）：token 压力制——不猜 token，读响应自带
// usage.prompt_tokens；预测下一轮将越 0.8×(窗口−保留输出−余量 65536) 即
// 触发。触发后先落盘（注入 SAVE_PROMPT，agent 用 fs 工具把续命状态写进
// 文件记忆），再把老段浓缩为单条摘要 checkpoint、保留近 16%。数值起点照
// 抄 DSH 压缩器（0.8/16%/65536），实测后调。
// 兜底（单轮超窗→工具结果落盘 spill+截断重试）随实测需要再接。
// ============================================================

import type { ChatMessage, ChatProvider, Usage } from "../provider/types.ts";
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

// 落盘轮 1 轮（T-127 批 1-5，P-120）：一次机会把状态写进 memory/，4 轮
// 时代的多次重写是输出费用大头之一；序列化单条上限同步收紧
const SAVE_TURNS_MAX = 1;
const MSG_SERIALIZE_CAP = 1200;
/** 浓缩输入总量上限（字符）：超了省略最早的并标注，防大结果把浓缩轮喂爆 */
const SERIALIZE_TOTAL_CAP = 60_000;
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
  const parts = messages.map((m) => {
    let content = m.content ?? "";
    for (const c of m.tool_calls ?? []) {
      content += `\n[调用 ${c.function.name} ${c.function.arguments.slice(0, 200)}]`;
    }
    if (m.role === "tool") content = `[${m.name ?? "tool"} 结果] ${content}`;
    if (content.length > MSG_SERIALIZE_CAP) content = content.slice(0, MSG_SERIALIZE_CAP) + "…";
    return `${m.role}: ${content}`;
  });
  // 总量上限（T-127 批 1-5）：从最新往回保留，预算内装不下最早的整批省略
  // 并标注——压缩后/压缩前体积比最高 0.95 的教训：上限必须同时压单条和总量
  let total = 0;
  let startIdx = parts.length;
  while (startIdx > 0) {
    const len = parts[startIdx - 1].length;
    if (total + len > SERIALIZE_TOTAL_CAP && startIdx < parts.length) break; // 至少保留最新一条
    total += len;
    startIdx--;
  }
  const kept = parts.slice(startIdx);
  const omitted = parts.length - kept.length;
  const body = kept.join("\n\n");
  return omitted > 0
    ? `（更早 ${omitted} 条已省略：超浓缩输入总量上限 ${SERIALIZE_TOTAL_CAP} 字符）\n\n${body}`
    : body;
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
    // 入参是末轮真实 promptTokens（批 1-5 起，P-120 根修）：即「下一轮的
    // 近似占用」；旧口径读整轮累计流量会在 2~3 轮的 run 上提前触发
    return lastRunPromptTokens > promptTokenLimit(this.cfg);
  }

  async compact(
    messages: ChatMessage[],
    provider: ChatProvider,
    opts?: {
      /** 本次 run 用过的 system 提示（批 1-5）：落盘轮以其开头——字节级
       *  同串吃 DeepSeek 整单元缓存，压缩落盘轮从「缓存全未命中」转「命中」；
       *  缺省沿用 messages 自带的 system 前缀（兼容旧调用） */
      systemPrompt?: string;
      /** 两轮用量回调（批 3 记账挂点）：compact-save / compact-summary */
      onUsage?: (kind: "compact-save" | "compact-summary", usage: Usage) => void;
    },
  ): Promise<CompactionResult> {
    // system 前缀：给了本次 run 的 system 提示就整体替换（messages 自带的
    // 可能是上次压缩时的陈旧前缀）；没给则保留原位前缀，均不参与浓缩
    let systemEnd = 0;
    while (systemEnd < messages.length && messages[systemEnd].role === "system") {
      systemEnd++;
    }
    const systemPrefix: ChatMessage[] = opts?.systemPrompt
      ? [{ role: "system", content: opts.systemPrompt }]
      : messages.slice(0, systemEnd);
    const body = messages.slice(systemEnd);

    const mergeUsage = (acc: Usage, add: Usage | null): void => {
      acc.promptTokens += add?.promptTokens ?? 0;
      acc.completionTokens += add?.completionTokens ?? 0;
    };
    const saveUsage: Usage = { promptTokens: 0, completionTokens: 0 };
    const summaryUsage: Usage = { promptTokens: 0, completionTokens: 0 };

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
      // ①落盘轮：agent 先把状态写进文件记忆（工具全走 fs 围栏）；
      // 对话以本次 run 用过的 system 提示开头（缓存整单元匹配）
      const conversation: ChatMessage[] = [
        ...systemPrefix,
        ...body,
        { role: "user", content: SAVE_PROMPT },
      ];
      for (let turn = 0; turn < SAVE_TURNS_MAX; turn++) {
        // 每轮独立限时（同 loop 轮超时口径）：卡流 provider 由 AbortSignal
        // 掐断，串行链不再被压缩轮无限挂住
        const result = await provider.turn(
          conversation,
          this.tools.map((t) => t.spec),
          undefined,
          AbortSignal.timeout(this.cfg.turnTimeoutMs ?? 120_000),
        );
        mergeUsage(saveUsage, result.usage);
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
      opts?.onUsage?.("compact-save", saveUsage);

      // ②浓缩轮：老段 → 单条摘要 checkpoint（限时同①，卡流不挂串行链）
      const summary = await provider.turn(
        [{ role: "user", content: SUMMARIZE_PROMPT + serializeMessages(old) }],
        [],
        undefined,
        AbortSignal.timeout(this.cfg.turnTimeoutMs ?? 120_000),
      );
      mergeUsage(summaryUsage, summary.usage);
      opts?.onUsage?.("compact-summary", summaryUsage);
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
