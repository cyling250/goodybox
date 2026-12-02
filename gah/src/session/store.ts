// ============================================================
// 会话持久化：JSONL 追加式 + 冷恢复。蓝图 §3 src/session。
// 每行一条完整 JSON（单次 append 原子性足够）；崩溃撕裂的尾行
// 在 load 时跳过——taskkill 强杀安全（对齐 DSH 存储口径）。
// ============================================================

import { promises as fs } from "node:fs";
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
    await this.append({ type: "message", tsMs: Date.now(), message });
  }

  async appendMeta(meta: Record<string, unknown>): Promise<void> {
    await this.append({ type: "meta", tsMs: Date.now(), meta });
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
    await this.append({
      type: "meta",
      tsMs: Date.now(),
      meta: { event: "session-compacted", messages },
    });
  }

  private async append(line: SessionLine): Promise<void> {
    this.lines.push(line);
    await fs.appendFile(this.filePath, JSON.stringify(line) + "\n", "utf8");
  }
}
