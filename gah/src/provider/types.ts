// ============================================================
// provider 协议公共类型：OpenAI 兼容 chat.completions 的最小子集。
// GAH 内核全部模块共用；零运行时依赖（类型只进不消，Node 24
// type stripping 直接跑 .ts）。
// ============================================================

export type ChatRole = "system" | "user" | "assistant" | "tool";

/** 一次工具调用（assistant 消息携带；arguments 为累积完成的 JSON 文本） */
export interface ToolCall {
  id: string;
  type: "function";
  function: { name: string; arguments: string };
}

export interface ChatMessage {
  role: ChatRole;
  content: string | null;
  tool_calls?: ToolCall[]; // assistant 带
  tool_call_id?: string; // tool 消息带
  name?: string; // tool 消息可带（工具名）
}

/** 注册给模型的工具描述（JSON Schema） */
export interface ToolSpec {
  name: string;
  description: string;
  parameters: Record<string, unknown>;
}

export interface Usage {
  promptTokens: number;
  completionTokens: number;
  /** 缓存命中输入 tokens（DeepSeek prompt_cache_hit_tokens；缺失按 0，批 3 记账） */
  cacheHitTokens?: number;
  /** 缓存未命中输入 tokens（prompt_cache_miss_tokens；缺失按 0——批 3 估价时
   *  两缓存字段全缺则整段按未命中保守计） */
  cacheMissTokens?: number;
}

export type FinishReason = string; // stop | tool_calls | length | content_filter | ...

/** 一轮对话的结果：完整 assistant 消息 + 用量（压缩判据读真实用量，蓝图 §2.5） */
export interface TurnResult {
  message: ChatMessage;
  finishReason: FinishReason;
  usage: Usage | null;
}

/** provider 统一接口：OpenAI 兼容客户端之外，测试夹具也实现它 */
export interface ChatProvider {
  /**
   * 流式跑一轮对话。
   * @param onDelta 增量文本回调（喂 SSE 上游；可不传）
   * @param signal 轮次取消信号（loop 的轮次超时用）
   */
  turn(
    messages: ChatMessage[],
    tools: ToolSpec[],
    onDelta?: (text: string) => void,
    signal?: AbortSignal,
    modelOverride?: string,
  ): Promise<TurnResult>;
}
