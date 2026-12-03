// ============================================================
// 本地数据库（T-109 第二批，用户批注「本地化数据库+类 SQL 按字段查询」）：
// node:sqlite（Node 24 内置，零依赖）。runs=每次 run 一行（含 wake 与 chat），
// events=逐事件流水（runId 外键语义）。全量持久化——工作流查询不再有保留期。
// 只读查询白名单：SELECT-only、单语句、仅 runs/events 两表、硬行数上限。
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

export interface RunsFilter {
  source?: string;
  status?: string;
  fromMs?: number;
  toMs?: number;
  q?: string; // text 子包含
  limit?: number; // 默认 200，上限 1000
}

export class RunDb {
  private readonly db: DatabaseSync;
  private readonly upsertStmt;
  private readonly eventStmt;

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
    this.upsertStmt = this.db.prepare(
      `INSERT INTO runs (id, source, text, status, createdAtMs, finishedAtMs, reply, error)
       VALUES (?, ?, ?, ?, ?, ?, ?, ?)
       ON CONFLICT(id) DO UPDATE SET source=excluded.source, text=excluded.text,
         status=excluded.status, finishedAtMs=excluded.finishedAtMs,
         reply=excluded.reply, error=excluded.error`,
    );
    this.eventStmt = this.db.prepare(
      `INSERT INTO events (runId, tsMs, type, data) VALUES (?, ?, ?, ?)`,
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

  appendEvent(e: EventRow): void {
    this.eventStmt.run(e.runId, e.tsMs, e.type, e.data ?? null);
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
    if (!/\bFROM\s+(runs|events)\b/i.test(trimmed)) {
      throw new Error("仅允许查询 runs / events 表");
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
