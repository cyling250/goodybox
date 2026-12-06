// 本地数据库用例（T-109 批2）：建表/upsert 幂等/结构化过滤/事件流/SELECT 白名单
// R5-09 追加：events 入库不切片保合法 JSON、runEvents 读回坏行容错
import { DatabaseSync } from "node:sqlite";
import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { EVENT_DATA_CAP, RunDb, toTimelineEvents } from "../src/db/db.ts";
import { capValue } from "../src/util/cap.ts";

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

  // R5-09：DB 层不再对 data 切片——对 stringify 产物切片必产非法 JSON（动态页
  // /run-events 整 run 400）；对象级截断前移到调用方（captureRunEvent），DB
  // 超限原样入库保保真
  it("appendEvent 超 4000 字符原样入库（不再切片产出非法 JSON），短数据原样", async () => {
    const { db } = await tmpDb();
    const big = JSON.stringify({ text: "x".repeat(9000) });
    db.appendEvent({ runId: "big", tsMs: 1, type: "assistant-message", data: big });
    db.appendEvent({ runId: "ok", tsMs: 2, type: "tool-call", data: '{"x":1}' });
    expect(db.queryEvents("big")[0]!.data).toBe(big);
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

  it("usage_log 记账（批 3）：写入、usageRows 窗口、usageDaily 按本地日×kind 聚合、白名单放行", async () => {
    const { db } = await tmpDb();
    const dayMs = (h: number, m = 0): number => {
      const d = new Date();
      d.setHours(h, m, 0, 0);
      return d.getTime();
    };
    db.appendUsage({ tsMs: dayMs(9), runId: "r1", kind: "run-auto", model: "m",
      promptTokens: 1000, completionTokens: 100, cacheHitTokens: 800 });
    db.appendUsage({ tsMs: dayMs(10), runId: "r1", kind: "run-auto", model: "m",
      promptTokens: 2000, completionTokens: 200, cacheHitTokens: 1600 });
    db.appendUsage({ tsMs: dayMs(11), runId: "c1", kind: "chat", model: "m",
      promptTokens: 500, completionTokens: 50, cacheHitTokens: 0 });
    // 昨天一行（窗口外对照）
    db.appendUsage({ tsMs: dayMs(9) - 86_400_000, runId: "y", kind: "run", model: "m",
      promptTokens: 99, completionTokens: 9, cacheHitTokens: 0 });

    const from = dayMs(0);
    const to = dayMs(23, 59);
    const rows = db.usageRows(from, to);
    expect(rows).toHaveLength(3);
    expect(rows[0].kind).toBe("run-auto");

    const daily = db.usageDaily(from, to);
    expect(daily).toHaveLength(2); // run-auto + chat（今天的）
    const auto = daily.find((r) => r.kind === "run-auto")!;
    expect(auto.requests).toBe(2);
    expect(auto.promptTokens).toBe(3000);
    expect(auto.completionTokens).toBe(300);
    expect(auto.cacheHitTokens).toBe(2400);
    expect(daily.find((r) => r.kind === "chat")!.requests).toBe(1);

    expect(() => db.selectReadOnly("SELECT kind, SUM(promptTokens) FROM usage_log GROUP BY kind")).not.toThrow();
    expect(() => db.selectReadOnly("DELETE FROM usage_log")).toThrow(/SELECT/);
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

// R5-09：/run-events 读回链路（main.ts handlers.runEvents = 截取最近 500 条 +
// toTimelineEvents）。工单用例①：新口径入库的超 cap 事件读回全部条目可 JSON
// 序列化；工单用例②：存量非法 JSON 坏行标 [损坏] 且不牵连其余条目
describe("toTimelineEvents（runEvents 读回容错，R5-09）", () => {
  it("data 超 EVENT_DATA_CAP 的事件：读回数组全部条目可 JSON 序列化、无异常", async () => {
    const { db } = await tmpDb();
    // 复刻 captureRunEvent 新入库口径：对象级 capValue 封顶后再 stringify
    //（多字段各 4000 封顶 → 整串仍超 EVENT_DATA_CAP，走 DB 层原样入库分支）
    const huge = {
      text: "x".repeat(9000),
      list: Array.from({ length: 80 }, () => "y".repeat(6000)),
    };
    db.appendEvent({
      runId: "big", tsMs: 1, type: "assistant-message",
      data: JSON.stringify(capValue(huge, EVENT_DATA_CAP)),
    });
    db.appendEvent({ runId: "big", tsMs: 2, type: "run-started", data: null });
    db.appendEvent({ runId: "big", tsMs: 3, type: "tool-call", data: '{"name":"fs"}' });

    const events = toTimelineEvents(db.queryEvents("big"));
    expect(events).toHaveLength(3);
    for (const e of events) expect(() => JSON.stringify(e)).not.toThrow();
    const big0 = events[0]!.data as { text: string; list: string[] };
    expect(big0.text.endsWith("…[截断]")).toBe(true);
    expect(big0.list).toHaveLength(50); // capValue 数组截前 50（obs 同口径）
    expect(JSON.stringify(big0).length).toBeGreaterThan(EVENT_DATA_CAP); // 超限原样入库
  });

  it("手工插入非法 JSON 坏行：该条 type 标 [损坏]、data 缺省，其余条目正常", async () => {
    const { db, file } = await tmpDb();
    db.appendEvent({ runId: "mix", tsMs: 1, type: "run-started", data: null });
    db.appendEvent({ runId: "mix", tsMs: 2, type: "assistant-message", data: JSON.stringify("good") });
    db.close();
    // 模拟存量坏行（历史切片残留：slice 后接「…[截断]」尾标必非法）——裸 SQL
    // 绕过 RunDb 直插，RunDb 无写入旁路（selectReadOnly 仅 SELECT）
    const raw = new DatabaseSync(file);
    raw.prepare(
      `INSERT INTO events (runId, tsMs, type, data) VALUES ('mix', 3, 'tool-result', 'bbbb…[截断]')`,
    ).run();
    raw.close();
    const reopened = new RunDb(file);
    const events = toTimelineEvents(reopened.queryEvents("mix"));
    reopened.close();
    expect(events).toHaveLength(3);
    expect(events[0]!.type).toBe("run-started");
    expect(events[0]!.data).toBeUndefined();
    expect(events[1]!.data).toBe("good");
    expect(events[2]!.type).toBe("tool-result[损坏]");
    expect(events[2]!.data).toBeUndefined();
    expect(() => JSON.stringify(events)).not.toThrow();
  });
});
