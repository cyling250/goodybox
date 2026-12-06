// ============================================================
// OpenAI 兼容统一客户端：chat.completions SSE 流式 + 工具调用增量累积 +
// 可重试（网络错/429/5xx）。蓝本 §3 src/provider； quirks 逐商覆盖 M3 再议。
// ============================================================

import type {
  ChatMessage,
  ChatProvider,
  FinishReason,
  ToolCall,
  ToolSpec,
  TurnResult,
  Usage,
} from "./types.ts";

export type ThinkingLevel = "off" | "low" | "medium" | "high";

export interface ProviderOptions {
  baseURL: string;
  apiKey: string;
  model: string;
  /** 预设 id（思考参数逐商映射用：glm/deepseek/openai 各家口径不同） */
  presetId?: string;
  /** 思考强度（T-116）：off=关闭；逐商映射见 applyThinking，可运行中热切换 */
  thinking?: ThinkingLevel;
  /** 可重试错误（网络断/429/5xx）的重试次数，默认 2（退避 1s/5s） */
  maxRetries?: number;
  /** 测试注入：替身 fetch（默认全局 fetch = undici） */
  fetchImpl?: typeof fetch;
  /** 测试注入：退避等待（默认真实 sleep） */
  sleepMs?: (ms: number) => Promise<void>;
}

interface SseChunk {
  choices?: Array<{
    delta?: {
      content?: string | null;
      tool_calls?: Array<{
        index: number;
        id?: string;
        function?: { name?: string; arguments?: string };
      }>;
    };
    finish_reason?: FinishReason | null;
  }>;
  usage?: {
    prompt_tokens?: number;
    completion_tokens?: number;
    prompt_cache_hit_tokens?: number;
    prompt_cache_miss_tokens?: number;
  } | null;
}

/** provider 层错误：带 HTTP 状态与是否可重试，loop 据此决定上报口径 */
export class ProviderError extends Error {
  readonly status: number | null;
  readonly retryable: boolean;
  constructor(message: string, status: number | null, retryable: boolean) {
    super(message);
    this.name = "ProviderError";
    this.status = status;
    this.retryable = retryable;
  }
}

const DEFAULT_RETRIES = 2;
const RETRY_DELAYS_MS = [1000, 5000];

export class OpenAiCompatProvider implements ChatProvider {
  private baseURL: string;
  private apiKey: string;
  private model: string;
  private presetId: string;
  private thinking: ThinkingLevel;
  private readonly maxRetries: number;
  private readonly fetchImpl: typeof fetch;
  private readonly sleepMs: (ms: number) => Promise<void>;

  constructor(opts: ProviderOptions) {
    this.baseURL = opts.baseURL.replace(/\/+$/, "");
    this.apiKey = opts.apiKey;
    this.model = opts.model;
    this.presetId = opts.presetId ?? "";
    this.thinking = opts.thinking ?? "off";
    this.maxRetries = opts.maxRetries ?? DEFAULT_RETRIES;
    this.fetchImpl = opts.fetchImpl ?? fetch;
    this.sleepMs = opts.sleepMs ?? ((ms) => new Promise((r) => setTimeout(r, ms)));
  }

  /** 思考强度热切换（T-116 web 控件；即时生效于下一轮） */
  setThinking(level: ThinkingLevel): void {
    this.thinking = level;
  }

  getThinking(): ThinkingLevel {
    return this.thinking;
  }

  /**
   * 模型 API 热更新（T-120 智能体设置页唯一编辑口）：baseURL/apiKey/model/
   * 预设进程内重建，下一轮即用新值（免侧车重启）；字段缺省 = 保持现值。
   */
  updateConfig(patch: { baseURL?: string; apiKey?: string; model?: string; presetId?: string }): void {
    if (typeof patch.baseURL === "string" && patch.baseURL.trim()) this.baseURL = patch.baseURL.trim().replace(/\/+$/, "");
    if (typeof patch.apiKey === "string") this.apiKey = patch.apiKey;
    if (typeof patch.model === "string" && patch.model.trim()) this.model = patch.model.trim();
    if (typeof patch.presetId === "string") this.presetId = patch.presetId;
  }

  /** 当前生效配置（网页回显用；apiKey 原样——本地单用户页面） */
  getConfig(): { baseURL: string; apiKey: string; model: string; presetId: string; thinking: ThinkingLevel } {
    return { baseURL: this.baseURL, apiKey: this.apiKey, model: this.model, presetId: this.presetId, thinking: this.thinking };
  }

  /**
   * 思考参数逐商映射（T-116）：glm=thinking.type enabled/disabled（API 现只收
   * 两态，高/中/低的粒度逐商校准后再接——quirks 逐商覆盖既有口径）；
   * deepseek=模型切 deepseek-reasoner；openai 系=reasoning_effort。
   * 端点不认这些字段时 400/422 → 自动剥离重发一次（翻译线同款先例）。
   */
  private applyThinking(body: Record<string, unknown>): boolean {
    if (this.thinking === "off") {
      if (this.presetId === "glm") body.thinking = { type: "disabled" };
      return "thinking" in body;
    }
    if (this.presetId === "glm") body.thinking = { type: "enabled" };
    else if (this.presetId === "deepseek") body.model = "deepseek-reasoner";
    else body.reasoning_effort = this.thinking;
    return true;
  }

  /**
   * 可中断退避（工单批3-8）：轮次 abort 立即以 signal.reason 抛出（同
   * turnOnce 对 fetch abort 的原样上抛口径），不再空等最长 5s 退避；
   * 无 signal 时保持注入/默认 sleep 原口径（测试注入 sleepMs 仍生效）。
   */
  private async backoffSleep(ms: number, signal?: AbortSignal): Promise<void> {
    if (!signal) {
      await this.sleepMs(ms);
      return;
    }
    if (signal.aborted) signal.throwIfAborted();
    await new Promise<void>((resolve, reject) => {
      let settled = false;
      const cleanup = () => signal.removeEventListener("abort", onAbort);
      const onAbort = () => {
        if (settled) return;
        settled = true;
        cleanup();
        reject(signal.reason);
      };
      signal.addEventListener("abort", onAbort, { once: true });
      this.sleepMs(ms).then(
        () => {
          if (settled) return;
          settled = true;
          cleanup();
          resolve();
        },
        (err) => {
          if (settled) return;
          settled = true;
          cleanup();
          reject(err);
        },
      );
    });
  }

  async turn(
    messages: ChatMessage[],
    tools: ToolSpec[],
    onDelta?: (text: string) => void,
    signal?: AbortSignal,
  ): Promise<TurnResult> {
    let lastErr: ProviderError | null = null;
    for (let attempt = 0; attempt <= this.maxRetries; attempt++) {
      // 轮次已 abort → 立即上抛（signal.reason 同 fetch abort 口径），不进
      // 重试也不空等（与 backoffSleep 双保险：abort 落在重试边界也能即刻退出）
      if (signal?.aborted) signal.throwIfAborted();
      if (attempt > 0) {
        await this.backoffSleep(RETRY_DELAYS_MS[Math.min(attempt - 1, RETRY_DELAYS_MS.length - 1)], signal);
      }
      try {
        return await this.turnOnce(messages, tools, onDelta, signal);
      } catch (err) {
        if (err instanceof ProviderError) {
          lastErr = err;
          if (!err.retryable) throw err;
          continue; // 退避后重试
        }
        throw err; // 编程错误不吞
      }
    }
    throw lastErr ?? new ProviderError("unreachable", null, false);
  }

  private async turnOnce(
    messages: ChatMessage[],
    tools: ToolSpec[],
    onDelta: ((text: string) => void) | undefined,
    signal: AbortSignal | undefined,
  ): Promise<TurnResult> {
    const body: Record<string, unknown> = {
      model: this.model,
      messages,
      stream: true,
      stream_options: { include_usage: true },
    };
    if (tools.length > 0) {
      body.tools = tools.map((t) => ({
        type: "function",
        function: { name: t.name, description: t.description, parameters: t.parameters },
      }));
      body.tool_choice = "auto";
    }
    const thinkingApplied = this.applyThinking(body);

    let resp: Response;
    try {
      resp = await this.fetchImpl(`${this.baseURL}/chat/completions`, {
        method: "POST",
        headers: {
          "content-type": "application/json",
          authorization: `Bearer ${this.apiKey}`,
        },
        body: JSON.stringify(body),
        signal,
      });
    } catch (err) {
      if (signal?.aborted) throw err; // 轮次超时/外部取消，原样上抛
      throw new ProviderError(`网络错误：${String(err)}`, null, true);
    }
    if (!resp.ok || !resp.body) {
      const text = await resp.text().catch(() => "");
      // 思考参数不被端点认可（400/422）→ 剥离后立即重发一次（一次性，
      // 不入重试环；翻译线同款降级先例）
      if (thinkingApplied && (resp.status === 400 || resp.status === 422)) {
        delete body.thinking;
        if (this.presetId === "deepseek") body.model = this.model;
        delete body.reasoning_effort;
        resp = await this.fetchImpl(`${this.baseURL}/chat/completions`, {
          method: "POST",
          headers: {
            "content-type": "application/json",
            authorization: `Bearer ${this.apiKey}`,
          },
          body: JSON.stringify(body),
          signal,
        });
        if (!resp.ok || !resp.body) {
          const text2 = await resp.text().catch(() => "");
          throw new ProviderError(
            `HTTP ${resp.status}：${text2.slice(0, 500)}`,
            resp.status || null,
            resp.status === 429 || resp.status >= 500,
          );
        }
      } else {
        const retryable = resp.status === 429 || resp.status >= 500;
        throw new ProviderError(
          `HTTP ${resp.status}：${text.slice(0, 500)}`,
          resp.status || null,
          retryable,
        );
      }
    }

    // ---- SSE 逐行解析：content 增量直通 onDelta；tool_calls 按 index 累积 ----
    let content = "";
    let finishReason: FinishReason | null = null;
    let usage: Usage | null = null;
    const toolAcc = new Map<number, ToolCall>();
    const reader = resp.body.getReader();
    const decoder = new TextDecoder();
    let buffer = "";
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      buffer += decoder.decode(value, { stream: true });
      let nl: number;
      while ((nl = buffer.indexOf("\n")) >= 0) {
        const line = buffer.slice(0, nl).replace(/\r$/, "");
        buffer = buffer.slice(nl + 1);
        if (!line.startsWith("data:")) continue;
        const payload = line.slice(5).trim();
        if (payload === "[DONE]") continue;
        let chunk: SseChunk;
        try {
          chunk = JSON.parse(payload) as SseChunk;
        } catch {
          continue; // 撕裂行容忍：跳过坏块
        }
        const choice = chunk.choices?.[0];
        if (choice?.delta?.content) {
          content += choice.delta.content;
          onDelta?.(choice.delta.content);
        }
        for (const tc of choice?.delta?.tool_calls ?? []) {
          const acc = toolAcc.get(tc.index) ?? {
            id: "",
            type: "function" as const,
            function: { name: "", arguments: "" },
          };
          if (tc.id) acc.id = tc.id;
          if (tc.function?.name) acc.function.name += tc.function.name;
          if (tc.function?.arguments) acc.function.arguments += tc.function.arguments;
          toolAcc.set(tc.index, acc);
        }
        if (choice?.finish_reason) finishReason = choice.finish_reason;
        if (chunk.usage) {
          usage = {
            promptTokens: chunk.usage.prompt_tokens ?? 0,
            completionTokens: chunk.usage.completion_tokens ?? 0,
            // 缓存三分（批 3 记账）：DeepSeek 回包带 prompt_cache_*；缺失按 0
            ...(chunk.usage.prompt_cache_hit_tokens !== undefined
              ? { cacheHitTokens: chunk.usage.prompt_cache_hit_tokens }
              : {}),
            ...(chunk.usage.prompt_cache_miss_tokens !== undefined
              ? { cacheMissTokens: chunk.usage.prompt_cache_miss_tokens }
              : {}),
          };
        }
      }
    }

    const toolCalls = [...toolAcc.entries()].sort((a, b) => a[0] - b[0]).map(([, v]) => v);
    const message: ChatMessage = {
      role: "assistant",
      content: content || null,
      ...(toolCalls.length > 0 ? { tool_calls: toolCalls } : {}),
    };
    return {
      message,
      finishReason: finishReason ?? (toolCalls.length > 0 ? "tool_calls" : "stop"),
      usage,
    };
  }
}
