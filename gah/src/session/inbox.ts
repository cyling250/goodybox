// ============================================================
// durable 收件箱（wake 队列）：JSONL 追加 + 状态折叠 + 冷恢复。
// 蓝图 §3 src/session「durable 收件箱（wake 队列）」；语义对照
// always-on 计划 §3.1 收件表（GoodyBox 侧 inbox.json 的姊妹件）。
// 每行 = 该条目的全量快照，后行覆盖前行（last-wins 折叠）。
// ============================================================

import { appendFileSync, promises as fs } from "node:fs";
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
  /** 删除墓碑（T-109 增删查）：折叠后条目从列表消失，文件层审计保留 */
  deleted?: boolean;
  /** 无历史 run 显式标记（T-127 批 1-2）：有值取字段；缺省按 isStateless 规则判定 */
  stateless?: boolean;
}

/**
 * 无历史判定（T-127 批 1-2）：显式 stateless 字段有值取字段（后续唤醒继承
 * 排定它的那次 run 的模式）；否则 schedule 源且非延迟投递（三件套/用户
 * CRON 即时入箱）即无历史 run——不背主时间线、转录写 autolog/。延迟唤醒
 * （schedule_wake follow-up）默认回主时间线接着干，除非排定时显式带上。
 */
export function isStateless(
  item: Pick<WakeItem, "source" | "deliverAtMs" | "stateless">,
): boolean {
  if (item.stateless !== undefined) return item.stateless;
  return item.source === "schedule" && item.deliverAtMs === undefined;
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
    for (const item of recovered) this.appendSnapshot(item);
  }

  async enqueue(
    source: string,
    text: string,
    deliverAtMs?: number,
    dedupKey?: string,
    stateless?: boolean,
  ): Promise<WakeItem> {
    // 幂等闸（第二道，与投递方 in-flight 互补）：同 dedupKey 的未完条目存在
    // 即返回原条目——重复投递（重拍/重启重投）不再引发重复 run（月报 4 连跑实锤）
    if (dedupKey) {
      const existing = this.ordered.find(
        (i) =>
          i.dedupKey === dedupKey &&
          !i.deleted &&
          (i.status === "pending" || i.status === "running"),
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
      ...(stateless === undefined ? {} : { stateless }),
    };
    this.byId.set(item.id, item);
    this.ordered.push(item);
    this.appendSnapshot(item);
    this.onEnqueued?.();
    return item;
  }

  /** 到期检查（排空节拍器用）：有 deliverAtMs 到期的条目即踢排空 */
  hasDue(): boolean {
    const now = Date.now();
    return this.ordered.some(
      (i) =>
        !i.deleted &&
        i.status === "pending" &&
        (!i.deliverAtMs || i.deliverAtMs <= now),
    );
  }

  /** tombstone 删除（谁都不许改，只许删）：追加 deleted 快照；支持批量。
   *  返回实际删除的条数（不存在/已删的不计）。 */
  async deleteIds(ids: string[]): Promise<number> {
    let n = 0;
    for (const id of ids) {
      const item = this.byId.get(id);
      if (!item || item.deleted) continue;
      item.deleted = true;
      this.appendSnapshot(item);
      n++;
    }
    if (n > 0) this.onEnqueued?.();
    return n;
  }

  /** 折叠视图里的条目是否已删（gateway /inbox 过滤用） */
  isDeleted(id: string): boolean {
    return this.byId.get(id)?.deleted ?? false;
  }

  async setStatus(id: string, patch: StatusPatch): Promise<void> {
    const item = this.byId.get(id);
    if (!item) return;
    Object.assign(item, patch);
    this.appendSnapshot(item);
  }

  /** 取最老的到期 pending，取即认领（T-127 批 1-1，P-119 根修主刀）：同步置
   *  running+startedAtMs 并落快照后再返回。旧口径取件不改状态、条目等
   *  runWakeItem 开跑才转 running，窗口期内另一个排空循环取到同一条目重复
   *  执行（12-05 实测 45 条定时跑 85 次）——认领必须在让出事件循环之前完成 */
  takeNextPending(): WakeItem | undefined {
    const now = Date.now();
    const item = this.ordered.find(
      (i) =>
        !i.deleted &&
        i.status === "pending" &&
        (!i.deliverAtMs || i.deliverAtMs <= now),
    );
    if (!item) return undefined;
    item.status = "running";
    item.startedAtMs = Date.now();
    this.appendSnapshot(item);
    return item;
  }

  pendingCount(): number {
    return this.ordered.filter((i) => !i.deleted && i.status === "pending").length;
  }

  all(): readonly WakeItem[] {
    return this.ordered;
  }

  /** 快照落盘：同步追加（store.ts/obs.ts 同款论证）——libuv 线程池下并发
   *  appendFile 落盘顺序不保证等于调用序，而折叠按行序 last-wins，乱序即
   *  旧状态覆写新状态（重启后 done 回退 pending 被重复执行）；事件低频、
   *  单条小，同步微秒级阻塞对单线程侧车无红线顾虑 */
  private appendSnapshot(item: WakeItem): void {
    appendFileSync(this.filePath, JSON.stringify(item) + "\n", "utf8");
  }
}
