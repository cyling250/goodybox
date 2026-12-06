// ============================================================
// 会话持久化：JSONL 追加式 + 冷恢复。蓝图 §3 src/session。
// 每行一条完整 JSON（单次 append 原子性足够）；崩溃撕裂的尾行
// 在 load 时跳过——taskkill 强杀安全（对齐 DSH 存储口径）。
// ============================================================

import { appendFileSync, mkdirSync, promises as fs, readdirSync, statSync, unlinkSync } from "node:fs";
import path from "node:path";
import type { ChatMessage } from "../provider/types.ts";

export type SessionLine =
  | { type: "message"; tsMs: number; message: ChatMessage }
  | { type: "meta"; tsMs: number; meta: Record<string, unknown> };

export class JsonlSession {
  private readonly filePath: string;
  private lines: SessionLine[] = [];
  /** load 时跳过的坏行数（观测用） */
  skippedLines = 0;

  constructor(filePath: string) {
    this.filePath = filePath;
  }

  /** 冷恢复：读全量折叠。坏行跳过不炸（崩溃尾行半行是常态） */
  async load(): Promise<void> {
    this.lines = [];
    this.skippedLines = 0;
    let raw: string;
    try {
      raw = await fs.readFile(this.filePath, "utf8");
    } catch {
      return; // 首启无文件
    }
    for (const line of raw.split("\n")) {
      const trimmed = line.trim();
      if (!trimmed) continue;
      try {
        this.lines.push(JSON.parse(trimmed) as SessionLine);
      } catch {
        this.skippedLines++;
      }
    }
  }

  async appendMessage(message: ChatMessage): Promise<void> {
    this.append({ type: "message", tsMs: Date.now(), message });
  }

  async appendMeta(meta: Record<string, unknown>): Promise<void> {
    this.append({ type: "meta", tsMs: Date.now(), meta });
  }

  /**
   * 折叠视图：全部 message 行（供 loop 作 base 消息）；遇到
   * session-compacted meta 行则消息流重置为其携带的压缩后基线
   *（压缩 v1，蓝图 §2.5——冷恢复同口径折叠）
   */
  messages(): ChatMessage[] {
    const arr: ChatMessage[] = [];
    for (const line of this.lines) {
      if (line.type === "message") {
        arr.push(line.message);
      } else if (line.type === "meta") {
        const meta = line.meta as { event?: string; messages?: ChatMessage[] };
        if (meta.event === "session-compacted" && Array.isArray(meta.messages)) {
          arr.length = 0;
          arr.push(...meta.messages);
        }
      }
    }
    return arr;
  }

  /** 压缩落账：以 meta 行携带压缩后基线（折叠时重置消息流） */
  async appendCompacted(messages: ChatMessage[]): Promise<void> {
    this.append({
      type: "meta",
      tsMs: Date.now(),
      meta: { event: "session-compacted", messages },
    });
  }

  private append(line: SessionLine): void {
    this.lines.push(line);
    // 同步追加（obs.ts 同款论证）：libuv 线程池下并发 appendFile 落盘顺序
    // 不保证等于调用序，而消费方按行序折叠（last-wins），乱序即旧状态覆写
    // 新状态（重启后 done 回退 pending 被重复执行）；事件低频、单条小，
    // 同步微秒级阻塞对单线程侧车无红线顾虑
    appendFileSync(this.filePath, JSON.stringify(line) + "\n", "utf8");
  }
}

/**
 * 按日分文件的追加转录（T-127 批 1-2）：无历史 run（定时任务）的转录流水
 * 写 <dir>/<YYYY-MM-DD>.jsonl，只增不读进上下文——「状态在域数据与记忆里，
 * 不在转录里」（蓝图原则①）。构造时清 30 天前的旧档（流水无回读价值，
 * 磁盘卫生）；追加同 JsonlSession 的同步写论证（行序=调用序）。
 */
export class AppendLog {
  private readonly dir: string;
  private static readonly RETAIN_MS = 30 * 24 * 3600_000;

  constructor(dir: string) {
    this.dir = dir;
    try {
      mkdirSync(dir, { recursive: true });
    } catch {
      // 目录已存在等——追加时再真报错
    }
    const cutoff = Date.now() - AppendLog.RETAIN_MS;
    let files: string[];
    try {
      files = readdirSync(dir);
    } catch {
      return;
    }
    for (const f of files) {
      if (!f.endsWith(".jsonl")) continue;
      try {
        if (statSync(path.join(dir, f)).mtimeMs < cutoff) unlinkSync(path.join(dir, f));
      } catch {
        // 单个旧档清理失败不影响本档
      }
    }
  }

  async appendMessage(message: ChatMessage): Promise<void> {
    this.append({ type: "message", tsMs: Date.now(), message });
  }

  async appendMeta(meta: Record<string, unknown>): Promise<void> {
    this.append({ type: "meta", tsMs: Date.now(), meta });
  }

  private append(line: SessionLine): void {
    const d = new Date();
    const pad = (n: number) => String(n).padStart(2, "0");
    const file = path.join(this.dir, `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}.jsonl`);
    appendFileSync(file, JSON.stringify(line) + "\n", "utf8");
  }
}
