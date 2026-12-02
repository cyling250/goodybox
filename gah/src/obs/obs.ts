// ============================================================
// 可观测性（用户知情权延伸）：feed 事件持久化（JSONL 追加 + 大小轮转）
// + 工具调用统计 + 三件套调度统计，重启回放重建。web /obs 端点消费——
// 调用频率、调用内容、报错一站式可查，不再只留在内存环形缓冲里。
// 蓝图 §2 视图二（动态）的持久化底座；M2 注「Feed 持久化随交互闭环再议」，
// 本件即其落位。
// ============================================================

import {
  appendFileSync,
  existsSync,
  mkdirSync,
  readFileSync,
  renameSync,
  statSync,
  unlinkSync,
} from "node:fs";
import path from "node:path";
import type { FeedEvent } from "../feed/feed.ts";

/** 落盘事件内字符串字段截断上限（参数/结果超长截断，全文在会话 JSONL） */
const PAYLOAD_CAP = 4000;
/** 轮转阈值（默认 2MB；只留一代旧档，观测数据允许有损） */
export const DEFAULT_ROTATE_BYTES = 2 * 1024 * 1024;
/** 内存环形：全部事件 / 工具调用明细（回放后仍可查近期历史） */
const EVENT_RING = 200;
const CALL_RING = 120;

export interface ToolStat {
  name: string;
  calls: number;
  errors: number;
  lastCallMs?: number;
  lastErrorMs?: number;
  lastError?: string;
}

export interface ScheduleStat {
  kind: string;
  runs: number;
  errors: number;
  lastRunMs?: number;
  lastErrorMs?: number;
  lastError?: string;
  lastReply?: string;
}

export interface ObsSnapshot {
  tools: ToolStat[];
  schedules: ScheduleStat[];
  calls: FeedEvent[];
  events: FeedEvent[];
}

/** 三件套 kind 判别（AgentInboxModule 三条预置 prompt 的固定措辞）；
 *  返回 null 即非三件套 run（手动/对话/任务），不进调度统计 */
export function scheduleKind(text: string): string | null {
  if (text.includes("待办自动管理")) return "待办自动管理";
  if (text.includes("月报探查")) return "月报探查";
  if (text.includes("定时归纳")) return "记录归纳";
  return null;
}

/** 字符串字段截断（浅递归，深度 3 内）；非容器原样返回 */
function capValue(value: unknown, depth = 0): unknown {
  if (typeof value === "string") {
    return value.length > PAYLOAD_CAP ? value.slice(0, PAYLOAD_CAP) + "…[截断]" : value;
  }
  if (depth >= 3 || value === null || typeof value !== "object") return value;
  if (Array.isArray(value)) return value.slice(0, 50).map((v) => capValue(v, depth + 1));
  const out: Record<string, unknown> = {};
  for (const [k, v] of Object.entries(value as Record<string, unknown>)) {
    out[k] = capValue(v, depth + 1);
  }
  return out;
}

interface OpenRun {
  kind: string;
}

export class ObsLog {
  private readonly dir: string;
  private readonly rotateBytes: number;
  private readonly events: FeedEvent[] = [];
  private readonly calls: FeedEvent[] = [];
  private readonly tools = new Map<string, ToolStat>();
  private readonly schedules = new Map<string, ScheduleStat>();
  private readonly openRuns = new Map<string, OpenRun>();
  private fileSize = 0;

  constructor(obsDir: string, opts?: { rotateBytes?: number }) {
    this.dir = obsDir;
    this.rotateBytes = opts?.rotateBytes ?? DEFAULT_ROTATE_BYTES;
  }

  /** 冷恢复：折叠旧档+当前档，重建统计与环形（坏行跳过——强杀撕裂尾行同 inbox） */
  load(): void {
    mkdirSync(this.dir, { recursive: true });
    const current = path.join(this.dir, "events.jsonl");
    const old = path.join(this.dir, "events.old.jsonl");
    for (const file of [old, current]) {
      if (!existsSync(file)) continue;
      if (file === current) this.fileSize = statSync(file).size;
      for (const line of readFileSync(file, "utf8").split("\n")) {
        const trimmed = line.trim();
        if (!trimmed) continue;
        try {
          this.absorb(JSON.parse(trimmed) as FeedEvent);
        } catch {
          // 坏行跳过
        }
      }
    }
  }

  /** feed 订阅入口（同步——appendFileSync 微秒级，侧车单线程无红线顾虑） */
  record(evt: FeedEvent): void {
    const stored: FeedEvent = { ...evt, data: capValue(evt.data) };
    this.persist(stored);
    this.absorb(stored);
  }

  snapshot(): ObsSnapshot {
    const byRecency = <T extends { lastCallMs?: number; lastRunMs?: number }>(a: T, b: T): number =>
      (b.lastCallMs ?? b.lastRunMs ?? 0) - (a.lastCallMs ?? a.lastRunMs ?? 0);
    return {
      tools: [...this.tools.values()].sort(byRecency),
      schedules: [...this.schedules.values()].sort(byRecency),
      calls: this.calls.slice(-CALL_RING),
      events: this.events.slice(-EVENT_RING),
    };
  }

  private absorb(evt: FeedEvent): void {
    this.events.push(evt);
    if (this.events.length > EVENT_RING) this.events.shift();
    if (evt.type === "tool-call" || evt.type === "tool-result") {
      this.calls.push(evt);
      if (this.calls.length > CALL_RING) this.calls.shift();
    }

    const data = (evt.data ?? {}) as Record<string, unknown>;
    if (evt.type === "tool-call") {
      const name = typeof data.name === "string" ? data.name : "未知工具";
      const stat = this.toolStat(name);
      stat.calls++;
      stat.lastCallMs = evt.tsMs;
      return;
    }
    if (evt.type === "tool-result") {
      // 错误口径 = 全项目工具文本约定「错误：」前缀（loop/mcp/tools 同款）
      const result = typeof data.result === "string" ? data.result : "";
      if (result.startsWith("错误：")) {
        const name = typeof data.name === "string" ? data.name : "未知工具";
        const stat = this.toolStat(name);
        stat.errors++;
        stat.lastErrorMs = evt.tsMs;
        stat.lastError = result.slice(0, 300);
      }
      return;
    }
    if (evt.type === "run-started") {
      const kind = scheduleKind(typeof data.userText === "string" ? data.userText : "");
      if (kind) this.openRuns.set(evt.runId ?? "", { kind });
      return;
    }
    if (evt.type === "run-finished") {
      const open = this.openRuns.get(evt.runId ?? "");
      if (!open) return;
      this.openRuns.delete(evt.runId ?? "");
      const stat = this.scheduleStat(open.kind);
      stat.runs++;
      stat.lastRunMs = evt.tsMs;
      if (typeof data.reply === "string") stat.lastReply = data.reply.slice(0, 200);
      return;
    }
    if (evt.type === "run-error") {
      const open = this.openRuns.get(evt.runId ?? "");
      if (!open) return;
      this.openRuns.delete(evt.runId ?? "");
      const stat = this.scheduleStat(open.kind);
      stat.errors++;
      stat.lastErrorMs = evt.tsMs;
      stat.lastError = String(data.error ?? "").slice(0, 300);
    }
  }

  private toolStat(name: string): ToolStat {
    let stat = this.tools.get(name);
    if (!stat) {
      stat = { name, calls: 0, errors: 0 };
      this.tools.set(name, stat);
    }
    return stat;
  }

  private scheduleStat(kind: string): ScheduleStat {
    let stat = this.schedules.get(kind);
    if (!stat) {
      stat = { kind, runs: 0, errors: 0 };
      this.schedules.set(kind, stat);
    }
    return stat;
  }

  private persist(evt: FeedEvent): void {
    const current = path.join(this.dir, "events.jsonl");
    if (this.fileSize >= this.rotateBytes) {
      const old = path.join(this.dir, "events.old.jsonl");
      try {
        unlinkSync(old);
      } catch {
        // 首轮转无旧档
      }
      try {
        renameSync(current, old);
        this.fileSize = 0;
      } catch {
        // 当前档不存在（load 未建）——本轮转跳过
      }
    }
    const line = JSON.stringify(evt) + "\n";
    try {
      appendFileSync(current, line, "utf8");
      this.fileSize += Buffer.byteLength(line, "utf8");
    } catch {
      // 观测落盘失败不拖累工作链路（feed 订阅方异常不拖累发布方同口径）
    }
  }
}
