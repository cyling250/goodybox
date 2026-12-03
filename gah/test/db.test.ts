// 本地数据库用例（T-109 批2）：建表/upsert 幂等/结构化过滤/事件流/SELECT 白名单
import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { RunDb } from "../src/db/db.ts";

async function tmpDb(): Promise<{ db: RunDb; file: string }> {
  const dir = await mkdtemp(path.join(tmpdir(), "gah-db-"));
  const file = path.join(dir, "gah.db");
  return { db: new RunDb(file), file };
}

const run = (id: string, over: Partial<Parameters<RunDb["upsertRun"]>[0]> = {}) => ({
  id, source: "manual", text: "文本 " + id, status: "done",
  createdAtMs: 1000, finishedAtMs: 2000, reply: null, error: null, ...over,
});

describe("RunDb", () => {
  it("upsert 幂等（同 id 覆盖）；结构化过滤 source/status/q/时间窗", async () => {
    const { db } = await tmpDb();
    db.upsertRun(run("a", { source: "manual", status: "done", createdAtMs: 100 }));
    db.upsertRun(run("b", { source: "schedule", status: "failed", createdAtMs: 200, error: "超时" }));
    db.upsertRun(run("c", { source: "schedule", status: "done", createdAtMs: 300, text: "月报探查专用词" }));
    db.upsertRun(run("c", { source: "schedule", status: "done", createdAtMs: 300, text: "月报探查专用词" })); // 幂等覆盖不增行

    expect(db.queryRuns({}).length).toBe(3);
    expect(db.queryRuns({ source: "schedule" }).map((r) => r.id)).toEqual(["c", "b"]); // createdAtMs DESC
    expect(db.queryRuns({ status: "failed" }).map((r) => r.id)).toEqual(["b"]);
    expect(db.queryRuns({ q: "月报探查专用词" }).map((r) => r.id)).toEqual(["c"]);
    expect(db.queryRuns({ fromMs: 150, toMs: 250 }).map((r) => r.id)).toEqual(["b"]);
    expect(db.queryRuns({ limit: 2 }).length).toBe(2);
  });

  it("事件流按 runId 查询，seq 有序", async () => {
    const { db } = await tmpDb();
    db.appendEvent({ runId: "r1", tsMs: 1, type: "run-started", data: null });
    db.appendEvent({ runId: "r2", tsMs: 2, type: "tool-call", data: '{"x":1}' });
    db.appendEvent({ runId: "r1", tsMs: 3, type: "run-finished", data: null });
    const r1 = db.queryEvents("r1");
    expect(r1.map((e) => e.type)).toEqual(["run-started", "run-finished"]);
    expect(db.queryEvents("r404")).toEqual([]);
  });

  it("selectReadOnly：合法 SELECT 出行列；非 SELECT/多语句/错表拒绝", async () => {
    const { db } = await tmpDb();
    db.upsertRun(run("a"));
    const ok = db.selectReadOnly("SELECT id, status FROM runs");
    expect(ok.columns).toEqual(["id", "status"]);
    expect(ok.rows).toEqual([{ id: "a", status: "done" }]);
    expect(() => db.selectReadOnly("DELETE FROM runs")).toThrow(/SELECT/);
    expect(() => db.selectReadOnly("SELECT 1; DELETE FROM runs")).toThrow(/SELECT/);
    expect(() => db.selectReadOnly("SELECT * FROM sqlite_master")).toThrow(/runs|events/);
    expect(() => db.selectReadOnly("SELECT * FROM events")).not.toThrow(); // events 表同样放行
  });

  it("冷恢复：重开同库数据完整（持久化闭环）", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-db2-"));
    const file = path.join(dir, "gah.db");
    const a = new RunDb(file);
    a.upsertRun(run("persist"));
    a.appendEvent({ runId: "persist", tsMs: 5, type: "run-started", data: null });
    a.close();
    const b = new RunDb(file);
    expect(b.queryRuns({}).map((r) => r.id)).toEqual(["persist"]);
    expect(b.queryEvents("persist")).toHaveLength(1);
    b.close();
  });
});
