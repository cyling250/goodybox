// ============================================================
// agent 循环：消息 → 模型 → 工具 → 结果 → 循环；并行工具调用；轮次超时。
// 蓝图 §3 src/loop。一个智能体一条工作时间线，串行由调用方（main 的
// 队列排空）保证——本类只负责单次 run 的回合推进。
// ============================================================

import { gateToolResult, isContextOverflow, PROACTIVE_GATE_CHARS, spillLargeToolResults } from "../compaction/spill.ts";
import { sanitizeToolPairing } from "../session/sanitize.ts";
import type {
  ChatMessage,
  ChatProvider,
  ToolCall,
  ToolSpec,
  Usage,
} from "../provider/types.ts";

export type RunEventType =
  | "run-started"
  | "assistant-message"
  | "tool-call"
  | "tool-result"
  | "spill"
  | "run-finished"
  | "run-error";

export interface RunEvent {
  type: RunEventType;
  runId: string;
  tsMs: number;
  data?: unknown;
}

export interface Tool {
  spec: ToolSpec;
  /** 入参为模型给的 JSON 文本；返回给模型的文本结果（错误也以文本返回，让模型自纠） */
  execute(argsText: string): Promise<string>;
}

export interface LoopOptions {
  /** 回合上限（防失控，默认 16） */
  maxTurns?: number;
  /** 单轮模型调用超时（默认 120s） */
  turnTimeoutMs?: number;
  /** 稳定前缀（persona+AGENTS.md+记忆索引，蓝图 §2.5 第①②层），每轮装配在最前 */
  systemPrompt?: string;
  /** spill 兜底目录（蓝图 §2.5：单轮超窗→大工具结果落盘+同轮重试；缺省关闭）。
   *  也是主动闸的落盘目录（批 1-4）：结果超 toolResultCapChars 落盘回引用 */
  spillDir?: string;
  /** 主动闸阈值（T-127 批 1-4，默认 8192，0 关）：工具结果超过阈值不再原样
   *  进上下文——全文落盘 spillDir、模型只见 stub；大结果不进历史（R2 根修） */
  toolResultCapChars?: number;
  /** 工具开关（T-115 MCP 页逐项开关）：返回 false 的工具不进模型工具面；
   *  模型点名调用已禁用工具以文本回告（模型可自纠改道），每次 run 现查 */
  toolEnabled?: (name: string) => boolean;
  /** 极简生命周期 beforeTool 钩子（Pi/Claude 启发）：返回 block=true 即拦截并回告原因 */
  beforeTool?: (ctx: {
    toolName: string;
    argsText: string;
    runId: string;
  }) => Promise<{ block: false } | { block: true; reason: string; hookName?: string }>;
  onEvent?: (e: RunEvent) => void;
}

export interface RunOutcome {
  reply: string;
  turns: number;
  usage: Usage;
  /** 末轮真实 promptTokens（T-127 批 1-5，P-120 根修）：压缩判据读「当前
   *  真实占用」而非整轮累计流量——2~3 轮的 run 不再在三分之一线就触发 */
  lastPromptTokens: number;
  /** 本次 run 追加的全部消息（按序，供会话 JSONL 追加落盘） */
  newMessages: ChatMessage[];
}

export class LoopError extends Error {
  constructor(message: string) {
    super(message);
    this.name = "LoopError";
  }
}

const DEFAULT_MAX_TURNS = 16;
const DEFAULT_TURN_TIMEOUT_MS = 120_000;

/** 并行执行工具调用，错误以文本回填（模型可见自纠）；loop 与压缩落盘轮共用。
 *  enabledOf 可选：已禁用工具以文本回告（模型可见，可自纠改道——T-115） */
export async function executeToolCalls(
  calls: ToolCall[],
  tools: Tool[],
  enabledOf?: (name: string) => boolean,
  beforeTool?: LoopOptions["beforeTool"],
  runId = "",
): Promise<string[]> {
  return Promise.all(
    calls.map(async (call) => {
      const tool = tools.find((t) => t.spec.name === call.function.name);
      if (!tool) return `错误：未知工具 ${call.function.name}`;
      if (enabledOf && !enabledOf(call.function.name))
        return `错误：工具 ${call.function.name} 已被用户禁用，请改用其它方式完成`;
      if (beforeTool) {
        try {
          const decision = await beforeTool({
            toolName: call.function.name,
            argsText: call.function.arguments,
            runId,
          });
          if (decision.block) {
            return `钩子拦截（${decision.hookName ?? "hook"}）：${decision.reason}`;
          }
        } catch {
          // 钩子异常隔离，不拖垮主工具执行
        }
      }
      try {
        return await tool.execute(call.function.arguments);
      } catch (err) {
        return `错误：${String(err)}`;
      }
    }),
  );
}

export class AgentLoop {
  private readonly provider: ChatProvider;
  private tools: Tool[];
  private readonly maxTurns: number;
  private readonly turnTimeoutMs: number;
  private readonly systemPrompt?: string;
  private readonly spillDir?: string;
  private readonly toolResultCapChars: number;
  private readonly toolEnabled?: (name: string) => boolean;
  private readonly beforeTool?: LoopOptions["beforeTool"];
  private readonly onEvent: (e: RunEvent) => void;

  constructor(provider: ChatProvider, tools: Tool[], opts: LoopOptions = {}) {
    this.provider = provider;
    this.tools = tools;
    this.maxTurns = opts.maxTurns ?? DEFAULT_MAX_TURNS;
    this.turnTimeoutMs = opts.turnTimeoutMs ?? DEFAULT_TURN_TIMEOUT_MS;
    this.systemPrompt = opts.systemPrompt;
    this.spillDir = opts.spillDir;
    this.toolResultCapChars = opts.toolResultCapChars ?? PROACTIVE_GATE_CHARS;
    this.toolEnabled = opts.toolEnabled;
    this.beforeTool = opts.beforeTool;
    this.onEvent = opts.onEvent ?? (() => {});
  }

  /** 工具面热更新（T-120 MCP 模块/自定义 server 增删改查后调；下一轮生效） */
  setTools(tools: Tool[]): void {
    this.tools = tools;
  }

  specs(): ToolSpec[] {
    return this.tools
      .filter((t) => !this.toolEnabled || this.toolEnabled(t.spec.name))
      .map((t) => t.spec);
  }

  /**
   * 跑一次 run：system 前缀 + base 消息 + 用户文本，循环至模型不再要求工具调用。
   * onDelta 直通本轮文本增量（chat.send 流式输出用）。
   * systemPromptOverride 每轮刷新（当前时刻注入——长驻进程日期不能陈旧）。
   * 抛错（LoopError/ProviderError）时事件 run-error 已发，由调用方落库。
   */
  async run(
    base: ChatMessage[],
    userText: string,
    runId: string,
    onDelta?: (text: string) => void,
    systemPromptOverride?: string,
    modelOverride?: string,
  ): Promise<RunOutcome> {
    const emit = (type: RunEventType, data?: unknown) =>
      this.onEvent({ type, runId, tsMs: Date.now(), data });
    emit("run-started", { userText });

    const effectiveSystemPrompt = systemPromptOverride ?? this.systemPrompt;
    const prefixOffset = effectiveSystemPrompt ? 1 : 0;
    // base 先净化（P-107）：磁盘历史/压缩基线可能含悬空 tool 消息（协议
    // 400），净化只动 base——新增消息索引不受偏移影响
    const safeBase = sanitizeToolPairing(base);
    const working: ChatMessage[] = [
      ...(effectiveSystemPrompt
        ? [{ role: "system", content: effectiveSystemPrompt } as ChatMessage]
        : []),
      ...safeBase,
      { role: "user", content: userText },
    ];
    const usage: Usage = { promptTokens: 0, completionTokens: 0 };
    let lastPromptTokens = 0;
    let reply = "";

    for (let turn = 1; turn <= this.maxTurns; turn++) {
      const controller = new AbortController();
      const timer = setTimeout(() => controller.abort(), this.turnTimeoutMs);
      const enabledOf = (name: string) => !this.toolEnabled || this.toolEnabled(name);
      let result;
      try {
        result = await this.provider.turn(
          working,
          this.specs(),
          onDelta,
          controller.signal,
          modelOverride,
        );
      } catch (err) {
        // spill 兜底（蓝图 §2.5）：单轮超窗 → 大工具结果落盘 + 同轮回退重试。
        // 落盘后无可再 spill（阈值以上已清零），天然收敛不死循环
        if (this.spillDir && isContextOverflow(err)) {
          const { messages: spilled, spilled: files } = spillLargeToolResults(
            working,
            this.spillDir,
          );
          if (files.length > 0) {
            emit("spill", { turn, files });
            working.length = 0;
            working.push(...spilled);
            turn--; // 同轮回退重试（不计新回合）
            continue;
          }
        }
        emit("run-error", { turn, error: String(err) });
        throw err instanceof LoopError
          ? err
          : new LoopError(`第 ${turn} 轮模型调用失败：${String(err)}`);
      } finally {
        clearTimeout(timer);
      }

      usage.promptTokens += result.usage?.promptTokens ?? 0;
      usage.completionTokens += result.usage?.completionTokens ?? 0;
      // 缓存三分累计（批 3 记账）：字段缺失按 0，有报即累加
      usage.cacheHitTokens = (usage.cacheHitTokens ?? 0) + (result.usage?.cacheHitTokens ?? 0);
      usage.cacheMissTokens = (usage.cacheMissTokens ?? 0) + (result.usage?.cacheMissTokens ?? 0);
      lastPromptTokens = result.usage?.promptTokens ?? 0;
      working.push(result.message);
      emit("assistant-message", { turn, message: result.message });

      const calls = result.message.tool_calls ?? [];
      if (calls.length === 0) {
        reply = result.message.content ?? "";
        emit("run-finished", { turns: turn, reply });
        return {
          reply,
          turns: turn,
          usage,
          lastPromptTokens,
          newMessages: working.slice(safeBase.length + prefixOffset),
        };
      }

      // 工具调用事件先发后执行（T-114 时间线全量可见，T-128 批 3）：执行前按
      // calls 序逐个 emit tool-call——长 shell 命令执行期间事件流不再静默，
      // /run-events 时间线上「正在执行什么」即时可见。载荷字段不变
      //（turn/name/arguments）；成功路径每次调用仍恰好 1 条 tool-call + 1 条
      // tool-result（obs 统计按事件条数结算，只动时序不动计数）。
      // executeToolCalls 本身抛错时已发的 tool-call 无对应 tool-result——更
      // 真实的在飞状态，有意为之
      for (const call of calls) {
        emit("tool-call", { turn, name: call.function.name, arguments: call.function.arguments });
      }
      // 并行执行全部工具调用，结果按调用序回填 tool 消息；回填前过主动闸
      //（T-127 批 1-4）：超阈值结果全文落盘、模型只见 stub（大结果不进历史）
      const results = await executeToolCalls(calls, this.tools, enabledOf, this.beforeTool, runId);
      const gatedFiles: string[] = [];
      for (let i = 0; i < calls.length; i++) {
        let content = results[i];
        if (this.toolResultCapChars > 0) {
          const g = gateToolResult(
            content,
            this.spillDir,
            `${runId.slice(0, 8)}-${turn}-${i}`,
            this.toolResultCapChars,
          );
          if (g.file) gatedFiles.push(g.file);
          content = g.content;
        }
        emit("tool-result", { turn, name: calls[i].function.name, result: content });
        working.push({
          role: "tool",
          tool_call_id: calls[i].id,
          name: calls[i].function.name,
          content,
        });
      }
      if (gatedFiles.length > 0) {
        emit("spill", { proactive: true, turn, files: gatedFiles });
      }
    }
    emit("run-error", { error: `超过回合上限 ${this.maxTurns}` });
    throw new LoopError(`超过回合上限 ${this.maxTurns}`);
  }
}
