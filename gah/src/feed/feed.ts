// ============================================================
// Feed：自主 run 的产出时间线（蓝图 §2 视图二的内核映射）。
// 内存环形缓冲 + 订阅推送（SSE 上游）；持久化随 M2 交互闭环再议。
// ============================================================

export interface FeedEvent {
  seq: number;
  type: string;
  tsMs: number;
  runId?: string;
  data?: unknown;
}

export class Feed {
  private readonly cap: number;
  private readonly events: FeedEvent[] = [];
  private nextSeq = 1;
  private readonly subscribers = new Set<(e: FeedEvent) => void>();

  constructor(cap = 200) {
    this.cap = cap;
  }

  publish(type: string, runId?: string, data?: unknown): FeedEvent {
    const evt: FeedEvent = { seq: this.nextSeq++, type, tsMs: Date.now(), runId, data };
    this.events.push(evt);
    if (this.events.length > this.cap) this.events.shift();
    for (const sub of this.subscribers) {
      try {
        sub(evt);
      } catch {
        // 订阅方异常不拖累发布方
      }
    }
    return evt;
  }

  recent(n = 50): FeedEvent[] {
    return this.events.slice(-n);
  }

  /** 订阅新事件；返回退订函数（不回放历史，回放走 recent） */
  subscribe(cb: (e: FeedEvent) => void): () => void {
    this.subscribers.add(cb);
    return () => this.subscribers.delete(cb);
  }
}
