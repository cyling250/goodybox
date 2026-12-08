// ============================================================
// 本地数据库（T-109 第二批，用户批注「本地化数据库+类 SQL 按字段查询」）：
// node:sqlite（Node 24 内置，零依赖）。runs=每次 run 一行（含 wake 与 chat），
// events=逐事件流水（runId 外键语义），usage_log=每次模型调用一行（T-127 批 3
// 全量记账）。全量持久化——工作流查询不再有保留期。
// 只读查询白名单：SELECT-only、单语句、仅 runs/events/usage_log 三表、硬行数上限。
// ============================================================

import { DatabaseSync } from "node:sqlite";

export interface RunRow {
  id: string;
  source: string;
  text: string;
  status: string;
  createdAtMs: number;
  finishedAtMs: number | null;
  reply: string | null;
  error: string | null;
}

export interface EventRow {
  runId: string;
  tsMs: number;
  type: string;
  data: string | null;
}

/** usage_log 单行（批 3 记账）：kind ∈ run/run-auto/chat/compact-save/
 *  compact-summary/dream-plan/dream-apply/test；未命中输入 = prompt − 命中 */
export interface UsageRow {
  seq: number;
  tsMs: number;
  runId: string;
  kind: string;
  model: string;
  promptTokens: number;
  completionTokens: number;
  cacheHitTokens: number;
}

/** usageDaily 聚合行（本地日 × kind） */
export interface UsageDailyRow {
  day: string;
  kind: string;
  requests: number;
  promptTokens: number;
  completionTokens: number;
  cacheHitTokens: number;
}

export interface RunsFilter {
  source?: string;
  status?: string;
  fromMs?: number;
  toMs?: number;
  q?: string; // text 子包含
  limit?: number; // 默认 200，上限 1000
}

/** events.data 入库截断上限（R5-09 起截断前移到入库前的对象级：captureRunEvent
 *  以 capValue(data, EVENT_DATA_CAP) 封顶后再 stringify——对 stringify 产物做
 *  字符串切片必产非法 JSON，动态页 /run-events 解析整 run 400。assistant
 *  全文/256KB fs 读结果直写入库会把 events 表撑成磁盘无界——全文以会话 JSONL
 *  为准，DB 流水只留工作流视图所需摘要 */
export const EVENT_DATA_CAP = 4000;

/** events 保留期（工单批3 主审代决 30 天）：流水过保留期即清，防长期驻留膨胀 */
export const EVENT_RETENTION_MS = 30 * 86_400_000;

export class RunDb {
  private readonly db: DatabaseSync;
  private readonly upsertStmt;
  private readonly insertIfAbsentStmt;
  private readonly eventStmt;
  private readonly usageStmt;

  constructor(dbPath: string) {
    this.db = new DatabaseSync(dbPath);
    this.db.exec(`CREATE TABLE IF NOT EXISTS runs (
      id TEXT PRIMARY KEY,
      source TEXT NOT NULL,
      text TEXT NOT NULL,
      status TEXT NOT NULL,
      createdAtMs INTEGER NOT NULL,
      finishedAtMs INTEGER,
      reply TEXT,
      error TEXT)`);
    this.db.exec(`CREATE TABLE IF NOT EXISTS events (
      seq INTEGER PRIMARY KEY AUTOINCREMENT,
      runId TEXT NOT NULL,
      tsMs INTEGER NOT NULL,
      type TEXT NOT NULL,
      data TEXT)`);
    this.db.exec(`CREATE INDEX IF NOT EXISTS idx_events_run ON events(runId, seq)`);
    this.db.exec(`CREATE INDEX IF NOT EXISTS idx_runs_created ON runs(createdAtMs)`);
    // 全量记账（批 3，蓝图原则⑤）：每次模型调用一行；未命中 = prompt − 命中
    this.db.exec(`CREATE TABLE IF NOT EXISTS usage_log (
      seq INTEGER PRIMARY KEY AUTOINCREMENT,
      tsMs INTEGER NOT NULL,
      runId TEXT NOT NULL,
      kind TEXT NOT NULL,
      model TEXT NOT NULL,
      promptTokens INTEGER NOT NULL,
      completionTokens INTEGER NOT NULL,
      cacheHitTokens INTEGER NOT NULL DEFAULT 0)`);
    this.db.exec(`CREATE INDEX IF NOT EXISTS idx_usage_ts ON usage_log(tsMs)`);
    this.upsertStmt = this.db.prepare(
      `INSERT INTO runs (id, source, text, status, createdAtMs, finishedAtMs, reply, error)
       VALUES (?, ?, ?, ?, ?, ?, ?, ?)
       ON CONFLICT(id) DO UPDATE SET source=excluded.source, text=excluded.text,
         status=excluded.status, finishedAtMs=excluded.finishedAtMs,
         reply=excluded.reply, error=excluded.error`,
    );
    this.insertIfAbsentStmt = this.db.prepare(
      `INSERT OR IGNORE INTO runs (id, source, text, status, createdAtMs, finishedAtMs, reply, error)
       VALUES (?, ?, ?, ?, ?, ?, ?, ?)`,
    );
    this.eventStmt = this.db.prepare(
      `INSERT INTO events (runId, tsMs, type, data) VALUES (?, ?, ?, ?)`,
    );
    this.usageStmt = this.db.prepare(
      `INSERT INTO usage_log (tsMs, runId, kind, model, promptTokens, completionTokens, cacheHitTokens)
       VALUES (?, ?, ?, ?, ?, ?, ?)`,
    );
  }

  upsertRun(run: RunRow): void {
    this.upsertStmt.run(
      run.id,
      run.source,
      run.text,
      run.status,
      run.createdAtMs,
      run.finishedAtMs ?? null,
      run.reply ?? null,
      run.error ?? null,
    );
  }

  /**
   * 仅缺才插（冷回填专用，T-109 批2 数据完整性）：行已存在即整行跳过。
   * 不走 upsertRun 的原因——live 行总是比收件表快照新（reply 只在完成时落账、
   * done/failed 终态不可逆），整行让位可同时保住 reply 历史与终态不被回填覆写，
   * 且完全不影响 live 路径的 upsert 语义（running→done/failed 需要完整覆写）。
   * 返回是否真的插入了新行。
   */
  insertIfAbsent(run: RunRow): boolean {
    const res = this.insertIfAbsentStmt.run(
      run.id,
      run.source,
      run.text,
      run.status,
      run.createdAtMs,
      run.finishedAtMs ?? null,
      run.reply ?? null,
      run.error ?? null,
    );
    return Number(res.changes) > 0;
  }

  appendEvent(e: EventRow): void {
    // DB 层不再动 data（R5-09）：对象级截断已前移到调用方（captureRunEvent，
    // capValue 口径见 util/cap.ts），此处原字符串切片会产出非法 JSON。超限
    // 原样入库而非换成 {truncated:true}——data 恒为调用方 stringify 产物，
    // 封顶对象整体略超阈（多字段各 4000）是常态，整条丢弃损失更大；DB 层只
    // 守「不产出非法 JSON」一条底线，上限口径由调用方持 EVENT_DATA_CAP 保证
    this.eventStmt.run(e.runId, e.tsMs, e.type, e.data ?? null);
  }

  /** events 保留期清理：删 beforeMs 之前的流水行，返回删除数（调用方按日志口径告警） */
  pruneEvents(beforeMs: number): number {
    return Number(this.db.prepare(`DELETE FROM events WHERE tsMs < ?`).run(beforeMs).changes);
  }

  appendUsage(u: Omit<UsageRow, "seq">): void {
    this.usageStmt.run(
      u.tsMs,
      u.runId,
      u.kind,
      u.model,
      u.promptTokens,
      u.completionTokens,
      u.cacheHitTokens,
    );
  }

  /** 逐行读记账（估价按单次调用的时刻分高峰/闲时，逐行算再聚合） */
  usageRows(fromMs: number, toMs: number): UsageRow[] {
    return this.db
      .prepare(
        `SELECT seq, tsMs, runId, kind, model, promptTokens, completionTokens, cacheHitTokens
         FROM usage_log WHERE tsMs >= ? AND tsMs < ? ORDER BY tsMs`,
      )
      .all(fromMs, toMs) as unknown as UsageRow[];
  }

  /** 按本地日 × kind 聚合（面板与对账快路径；估价仍走 usageRows 逐行） */
  usageDaily(fromMs: number, toMs: number): UsageDailyRow[] {
    return this.db
      .prepare(
        `SELECT date(tsMs/1000, 'unixepoch', 'localtime') AS day, kind,
                COUNT(*) AS requests,
                SUM(promptTokens) AS promptTokens,
                SUM(completionTokens) AS completionTokens,
                SUM(cacheHitTokens) AS cacheHitTokens
         FROM usage_log WHERE tsMs >= ? AND tsMs < ?
         GROUP BY day, kind ORDER BY day DESC, kind`,
      )
      .all(fromMs, toMs) as unknown as UsageDailyRow[];
  }

  queryRuns(filter: RunsFilter = {}): RunRow[] {
    const limit = Math.min(Math.max(filter.limit ?? 200, 1), 1000);
    const where: string[] = [];
    const params: (string | number)[] = [];
    if (filter.source) {
      where.push("source = ?");
      params.push(filter.source);
    }
    if (filter.status) {
      where.push("status = ?");
      params.push(filter.status);
    }
    if (filter.fromMs !== undefined) {
      where.push("createdAtMs >= ?");
      params.push(filter.fromMs);
    }
    if (filter.toMs !== undefined) {
      where.push("createdAtMs <= ?");
      params.push(filter.toMs);
    }
    if (filter.q) {
      where.push("text LIKE ?");
      params.push(`%${filter.q}%`);
    }
    const sql =
      `SELECT id, source, text, status, createdAtMs, finishedAtMs, reply, error
       FROM runs ${where.length ? "WHERE " + where.join(" AND ") : ""}
       ORDER BY createdAtMs DESC LIMIT ${limit}`;
    return this.db.prepare(sql).all(...params) as unknown as RunRow[];
  }

  queryEvents(runId: string): EventRow[] {
    return this.db
      .prepare(`SELECT runId, tsMs, type, data FROM events WHERE runId = ? ORDER BY seq`)
      .all(runId) as unknown as EventRow[];
  }

  /** 类 SQL 高级查询：SELECT-only、单语句、硬行数上限（注入面最小化） */
  selectReadOnly(sql: string, hardCap = 500): { columns: string[]; rows: Record<string, unknown>[] } {
    const trimmed = sql.trim().replace(/;+\s*$/, "");
    if (!/^SELECT\s/i.test(trimmed) || /;/i.test(trimmed)) {
      throw new Error("仅允许单条 SELECT 语句");
    }
    if (!/\bFROM\s+(runs|events|usage_log)\b/i.test(trimmed)) {
      throw new Error("仅允许查询 runs / events / usage_log 表");
    }
    const stmt = this.db.prepare(trimmed);
    const columns = stmt.columns().map((c) => c.name);
    const rows: Record<string, unknown>[] = [];
    for (const row of stmt.iterate()) {
      rows.push(row as Record<string, unknown>);
      if (rows.length >= hardCap) break;
    }
    return { columns, rows };
  }

  close(): void {
    this.db.close();
  }
}

/** 工作流时间线条目（/run-events 响应形态，gateway handlers.runEvents 消费） */
export interface TimelineEvent {
  tsMs: number;
  type: string;
  data?: unknown;
}

/** events 行 → 时间线条目（R5-09 存量容错）：data 由 JSON.parse 还原；坏行
 *  （历史字符串切片残留等非法 JSON）不再让 handler 抛错、整条响应 400——该条
 *  data 缺省、type 加「[损坏]」后缀（网页 TYPE_LABEL[e.type] ?? e.type 对未知
 *  type 本就原样回显，损坏可见且不牵连其余条目），读回放这里与 queryEvents
 *  同居一层，main.ts 接线与单测共用同一实现 */
export function toTimelineEvents(rows: EventRow[]): TimelineEvent[] {
  return rows.map((r) => {
    if (r.data == null) return { tsMs: r.tsMs, type: r.type };
    try {
      return { tsMs: r.tsMs, type: r.type, data: JSON.parse(r.data) as unknown };
    } catch {
      return { tsMs: r.tsMs, type: r.type + "[损坏]" };
    }
  });
}
