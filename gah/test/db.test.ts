// 本地数据库用例（T-109 批2）：建表/upsert 幂等/结构化过滤/事件流/SELECT 白名单
import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { EVENT_DATA_CAP, RunDb } from "../src/db/db.ts";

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

  // 工单批3-2：assistant 全文/大读结果直写入库会把 events 表撑成磁盘无界——
  // 入库统一截断（对齐 obs.ts PAYLOAD_CAP 口径），全文以会话 JSONL 为准
  it("appendEvent 超 4000 字符截断并带尾标，短数据原样", async () => {
    const { db } = await tmpDb();
    db.appendEvent({ runId: "big", tsMs: 1, type: "assistant-message", data: "x".repeat(5000) });
    db.appendEvent({ runId: "ok", tsMs: 2, type: "tool-call", data: '{"x":1}' });
    const big = db.queryEvents("big")[0]!;
    expect(big.data).toBe("x".repeat(EVENT_DATA_CAP) + "…[截断]");
    expect(db.queryEvents("ok")[0]!.data).toBe('{"x":1}');
  });

  // 工单批3-2：events 保留期（30 天）——pruneEvents 删旧留新，返回删除数
  it("pruneEvents：删保留期之前旧行留新行，返回删除数", async () => {
    const { db } = await tmpDb();
    const day = 86_400_000;
    const now = Date.now();
    db.appendEvent({ runId: "old", tsMs: now - 31 * day, type: "run-started", data: null });
    db.appendEvent({ runId: "edge-old", tsMs: now - 30 * day - 1, type: "run-started", data: null });
    db.appendEvent({ runId: "fresh", tsMs: now - 29 * day, type: "run-started", data: null });
    db.appendEvent({ runId: "fresh", tsMs: now, type: "run-finished", data: null });
    const removed = db.pruneEvents(now - 30 * day);
    expect(removed).toBe(2); // 31 天前 + 30 天前 1ms（严格 < beforeMs）
    expect(db.queryEvents("old")).toEqual([]);
    expect(db.queryEvents("edge-old")).toEqual([]);
    expect(db.queryEvents("fresh").map((e) => e.type)).toEqual(["run-started", "run-finished"]);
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

// 冷回填保留语义（数据完整性批2）：回填走「仅缺才插」，既有行的 reply
// 历史与 done/failed 终态不被收件表快照覆写；live 全量覆写仍走 upsertRun
describe("RunDb.insertIfAbsent（冷回填）", () => {
  it("同 id 已有 done+reply 行：回填整行跳过，reply 与终态不变", async () => {
    const { db } = await tmpDb();
    db.upsertRun(run("done1", { status: "done", finishedAtMs: 2000, reply: "历史答复" }));
    // 模拟重启冷回填：同 id 带 reply=null 的收件表快照
    const inserted = db.insertIfAbsent(run("done1", { status: "pending", finishedAtMs: null, reply: null }));
    expect(inserted).toBe(false);
    const row = db.queryRuns({}).find((r) => r.id === "done1")!;
    expect(row.status).toBe("done");
    expect(row.reply).toBe("历史答复");
    expect(row.finishedAtMs).toBe(2000);
  });

  it("failed 行不被回填拉回 pending（error 保留）；全新条目正常插入", async () => {
    const { db } = await tmpDb();
    db.upsertRun(run("fail1", { status: "failed", error: "断网" }));
    db.insertIfAbsent(run("fail1", { status: "pending", error: null }));
    const kept = db.queryRuns({}).find((r) => r.id === "fail1")!;
    expect(kept.status).toBe("failed");
    expect(kept.error).toBe("断网");

    expect(db.insertIfAbsent(run("fresh1", { status: "pending", finishedAtMs: null }))).toBe(true);
    const fresh = db.queryRuns({}).find((r) => r.id === "fresh1")!;
    expect(fresh.status).toBe("pending");
    expect(db.queryRuns({}).length).toBe(2);
  });
});
