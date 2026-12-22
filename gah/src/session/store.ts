// ============================================================
// 会话持久化：JSONL 追加式 + 冷恢复。蓝图 §3 src/session。
// 每行一条完整 JSON（单次 append 原子性足够）；崩溃撕裂的尾行
// 在 load 时跳过——taskkill 强杀安全（对齐 DSH 存储口径）。
// ============================================================

import { randomUUID } from "node:crypto";
import { appendFileSync, mkdirSync, promises as fs, readdirSync, statSync, unlinkSync } from "node:fs";
import path from "node:path";
import type { ChatMessage } from "../provider/types.ts";

export interface SessionBranchSummary {
  id: string;
  tsMs: number;
  label: string;
  turns: number;
  preview: string;
  active: boolean;
}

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
   * session-compacted / session-branch meta 行则消息流重置为其携带的基线
   *（Pi Session Tree 启发：追加式保留全部分支，永不丢失历史）
   */
  messages(): ChatMessage[] {
    const arr: ChatMessage[] = [];
    for (const line of this.lines) {
      if (line.type === "message") {
        arr.push(line.message);
      } else if (line.type === "meta") {
        const meta = line.meta as { event?: string; messages?: ChatMessage[] };
        if (
          (meta.event === "session-compacted" || meta.event === "session-branch") &&
          Array.isArray(meta.messages)
        ) {
          arr.length = 0;
          arr.push(...meta.messages);
        }
      }
    }
    return arr;
  }

  /** 保存当前消息链为一个可回切分支快照（追加式，不丢任何历史） */
  private savedBranchSnapshots(): Map<string, { tsMs: number; label: string; messages: ChatMessage[] }> {
    const map = new Map<string, { tsMs: number; label: string; messages: ChatMessage[] }>();
    for (const line of this.lines) {
      if (line.type !== "meta") continue;
      const m = line.meta as {
        event?: string;
        branchId?: string;
        label?: string;
        messages?: ChatMessage[];
      };
      if (m.event === "session-branch-saved" && m.branchId && Array.isArray(m.messages)) {
        map.set(m.branchId, {
          tsMs: line.tsMs,
          label: m.label || "历史分支",
          messages: m.messages,
        });
      }
    }
    return map;
  }

  private currentBranchId(): string {
    let id = "main";
    for (const line of this.lines) {
      if (line.type !== "meta") continue;
      const m = line.meta as { event?: string; branchId?: string };
      if (m.event === "session-branch" && m.branchId) id = m.branchId;
    }
    return id;
  }

  private static stripInjectedClock(text: string): string {
    return text
      .replace(/\n{1,2}\[?当前时间：[^\n]*涉及「今天\/明天\/日期」[^\n]*$/u, "")
      .replace(/\n\[当前时间：[^\]]+\]\s*$/u, "")
      .trim();
  }

  private static previewOf(msgs: ChatMessage[]): string {
    const firstUser = msgs.find((m) => m.role === "user" && typeof m.content === "string" && m.content.trim());
    if (!firstUser || typeof firstUser.content !== "string") return "（空对话）";
    const cleaned = JsonlSession.stripInjectedClock(firstUser.content);
    return cleaned.slice(0, 60) + (cleaned.length > 60 ? "…" : "");
  }

  private static userTurnCount(msgs: ChatMessage[]): number {
    return msgs.filter((m) => m.role === "user").length;
  }

  /**
   * 从当前会话的第 keepUserTurns 轮用户对话处分叉（keepUserTurns=0 表示开全新分支）。
   * 分叉前自动把当前进度保存为快照，随时可切回，绝不丢数据。
   */
  async branchAtUserTurn(
    keepUserTurns: number,
    label?: string,
  ): Promise<{ branchId: string; savedBranchId: string | null; keptMessages: number }> {
    const cur = this.messages();
    const curId = this.currentBranchId();
    let savedBranchId: string | null = null;
    if (cur.length > 0) {
      savedBranchId = curId === "main" ? `br-${randomUUID().slice(0, 8)}` : curId;
      this.append({
        type: "meta",
        tsMs: Date.now(),
        meta: {
          event: "session-branch-saved",
          branchId: savedBranchId,
          label: `分支 ${JsonlSession.previewOf(cur).slice(0, 18)}`,
          messages: cur,
        },
      });
    }

    const kept: ChatMessage[] = [];
    let seenUsers = 0;
    const limit = Math.max(0, Math.floor(keepUserTurns));
    for (const msg of cur) {
      if (msg.role === "user") {
        if (seenUsers >= limit) break;
        seenUsers++;
      }
      kept.push(msg);
    }

    const branchId = `br-${randomUUID().slice(0, 8)}`;
    this.append({
      type: "meta",
      tsMs: Date.now(),
      meta: {
        event: "session-branch",
        branchId,
        parentBranchId: savedBranchId ?? curId,
        label: label || (limit === 0 ? "新对话分支" : `从第 ${limit} 轮分叉`),
        messages: kept,
      },
    });
    return { branchId, savedBranchId, keptMessages: kept.length };
  }

  /** 切换到已保存的历史分支（切换前自动保存当前未存档进度） */
  async checkoutBranch(targetBranchId: string): Promise<{ ok: boolean; messagesCount?: number; error?: string }> {
    const snapshots = this.savedBranchSnapshots();
    const target = snapshots.get(targetBranchId);
    if (!target) return { ok: false, error: "未找到该分支" };

    const cur = this.messages();
    const curId = this.currentBranchId();
    if (cur.length > 0 && curId !== targetBranchId) {
      const saveId = curId === "main" ? `br-${randomUUID().slice(0, 8)}` : curId;
      this.append({
        type: "meta",
        tsMs: Date.now(),
        meta: {
          event: "session-branch-saved",
          branchId: saveId,
          label: `分支 ${JsonlSession.previewOf(cur).slice(0, 18)}`,
          messages: cur,
        },
      });
    }

    this.append({
      type: "meta",
      tsMs: Date.now(),
      meta: {
        event: "session-branch",
        branchId: targetBranchId,
        label: target.label,
        messages: target.messages,
      },
    });
    return { ok: true, messagesCount: target.messages.length };
  }

  /** 列出当前活跃分支 + 全部已保存的历史分支（最新在前） */
  listBranches(): { activeBranchId: string; activeTurns: number; branches: SessionBranchSummary[] } {
    const activeId = this.currentBranchId();
    const curMsgs = this.messages();
    const snapshots = this.savedBranchSnapshots();
    const list: SessionBranchSummary[] = [
      {
        id: activeId,
        tsMs: Date.now(),
        label: activeId === "main" ? "当前主对话" : "当前分支",
        turns: JsonlSession.userTurnCount(curMsgs),
        preview: JsonlSession.previewOf(curMsgs),
        active: true,
      },
    ];
    for (const [id, snap] of snapshots.entries()) {
      if (id === activeId) continue;
      list.push({
        id,
        tsMs: snap.tsMs,
        label: snap.label,
        turns: JsonlSession.userTurnCount(snap.messages),
        preview: JsonlSession.previewOf(snap.messages),
        active: false,
      });
    }
    list.sort((a, b) => (a.active ? -1 : b.active ? 1 : b.tsMs - a.tsMs));
    return {
      activeBranchId: activeId,
      activeTurns: JsonlSession.userTurnCount(curMsgs),
      branches: list.slice(0, 12),
    };
  }

  /** 返回当前活跃分支适合网页回放的干净对话列表（剥离末尾时钟戳与内部 tool 帧） */
  chatHistoryForUi(): Array<{ role: "user" | "assistant"; content: string; userTurnIndex?: number }> {
    const out: Array<{ role: "user" | "assistant"; content: string; userTurnIndex?: number }> = [];
    let userTurn = 0;
    for (const m of this.messages()) {
      if (m.role === "user" && typeof m.content === "string" && m.content.trim()) {
        const cleaned = JsonlSession.stripInjectedClock(m.content);
        out.push({ role: "user", content: cleaned, userTurnIndex: userTurn });
        userTurn++;
      } else if (m.role === "assistant" && typeof m.content === "string" && m.content.trim()) {
        out.push({ role: "assistant", content: m.content.trim() });
      }
    }
    return out;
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
