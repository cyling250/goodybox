// ============================================================
// durable 收件箱（wake 队列）：JSONL 追加 + 状态折叠 + 冷恢复。
// 蓝图 §3 src/session「durable 收件箱（wake 队列）」；语义对照
// always-on 计划 §3.1 收件表（GoodyBox 侧 inbox.json 的姊妹件）。
// 每行 = 该条目的全量快照，后行覆盖前行（last-wins 折叠）。
// ============================================================

import { promises as fs } from "node:fs";
import { randomUUID } from "node:crypto";

export type WakeStatus = "pending" | "running" | "done" | "failed";

export interface WakeItem {
  id: string;
  source: string;
  text: string;
  createdAtMs: number;
  status: WakeStatus;
  startedAtMs?: number;
  finishedAtMs?: number;
  error?: string;
  /** 延迟投递（schedule_wake，A3 follow-up 底座）：到期前不进 pending 挑选 */
  deliverAtMs?: number;
  /** 幂等键（GoodyBox 收件事件 id 贯穿投递链）：同键 pending/running 存在即拒新入箱 */
  dedupKey?: string;
}

interface StatusPatch {
  status?: WakeStatus;
  startedAtMs?: number;
  finishedAtMs?: number;
  error?: string;
}

export class WakeInbox {
  private readonly filePath: string;
  private readonly ordered: WakeItem[] = []; // 按 createdAtMs 序
  private readonly byId = new Map<string, WakeItem>();
  /** 入队回调（main 接线：踢排空循环） */
  onEnqueued?: () => void;

  constructor(filePath: string) {
    this.filePath = filePath;
  }

  /** 冷恢复：折叠全量快照；崩溃遗留 running → 回退 pending（补跑） */
  async load(): Promise<void> {
    this.ordered.length = 0;
    this.byId.clear();
    let raw: string;
    try {
      raw = await fs.readFile(this.filePath, "utf8");
    } catch {
      return;
    }
    for (const line of raw.split("\n")) {
      const trimmed = line.trim();
      if (!trimmed) continue;
      try {
        const item = JSON.parse(trimmed) as WakeItem;
        const existing = this.byId.get(item.id);
        if (existing) {
          Object.assign(existing, item);
        } else {
          this.byId.set(item.id, item);
          this.ordered.push(item);
        }
      } catch {
        // 坏行跳过（强杀撕裂尾行）
      }
    }
    this.ordered.sort((a, b) => a.createdAtMs - b.createdAtMs);
    const recovered: WakeItem[] = [];
    for (const item of this.ordered) {
      if (item.status === "running") {
        item.status = "pending";
        delete item.startedAtMs;
        recovered.push(item);
      }
    }
    for (const item of recovered) await this.appendSnapshot(item);
  }

  async enqueue(
    source: string,
    text: string,
    deliverAtMs?: number,
    dedupKey?: string,
  ): Promise<WakeItem> {
    // 幂等闸（第二道，与投递方 in-flight 互补）：同 dedupKey 的未完条目存在
    // 即返回原条目——重复投递（重拍/重启重投）不再引发重复 run（月报 4 连跑实锤）
    if (dedupKey) {
      const existing = this.ordered.find(
        (i) => i.dedupKey === dedupKey && (i.status === "pending" || i.status === "running"),
      );
      if (existing) return existing;
    }
    const item: WakeItem = {
      id: randomUUID(),
      source,
      text,
      createdAtMs: Date.now(),
      status: "pending",
      ...(deliverAtMs ? { deliverAtMs } : {}),
      ...(dedupKey ? { dedupKey } : {}),
    };
    this.byId.set(item.id, item);
    this.ordered.push(item);
    await this.appendSnapshot(item);
    this.onEnqueued?.();
    return item;
  }

  /** 到期检查（排空节拍器用）：有 deliverAtMs 到期的条目即踢排空 */
  hasDue(): boolean {
    const now = Date.now();
    return this.ordered.some(
      (i) => i.status === "pending" && (!i.deliverAtMs || i.deliverAtMs <= now),
    );
  }

  async setStatus(id: string, patch: StatusPatch): Promise<void> {
    const item = this.byId.get(id);
    if (!item) return;
    Object.assign(item, patch);
    await this.appendSnapshot(item);
  }

  /** 取最老的到期 pending（不改状态——调用方置 running；延迟条目到期才可选） */
  takeNextPending(): WakeItem | undefined {
    const now = Date.now();
    return this.ordered.find(
      (i) => i.status === "pending" && (!i.deliverAtMs || i.deliverAtMs <= now),
    );
  }

  pendingCount(): number {
    return this.ordered.filter((i) => i.status === "pending").length;
  }

  all(): readonly WakeItem[] {
    return this.ordered;
  }

  private async appendSnapshot(item: WakeItem): Promise<void> {
    await fs.appendFile(this.filePath, JSON.stringify(item) + "\n", "utf8");
  }
}
