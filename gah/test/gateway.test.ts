// gateway 用例：单 token 鉴权、wake 入箱、feed 回放、SSE 推流；M2 三原语端点
//（chat 流式/task 创建与确认/question 回注）
import { mkdtemp, readFile, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { afterEach, describe, expect, it, vi } from "vitest";
import { Feed } from "../src/feed/feed.ts";
import { startGateway, type Gateway } from "../src/gateway/server.ts";
import { ObsLog } from "../src/obs/obs.ts";
import { QuestionStore } from "../src/questions/questions.ts";
import { UserTaskStore } from "../src/schedule/usertasks.ts";
import { WakeInbox } from "../src/session/inbox.ts";
import { TaskStore } from "../src/tasks/tasks.ts";

const gateways: Gateway[] = [];

afterEach(async () => {
  while (gateways.length > 0) await gateways.pop()!.close();
});

/** 测试用收件箱：文件落临时目录（wake 会真实写盘，不在包根留残留） */
async function testInbox(): Promise<WakeInbox> {
  const dir = await mkdtemp(path.join(tmpdir(), "gah-gw-"));
  return new WakeInbox(path.join(dir, "wake.jsonl"));
}

interface TestHarness {
  tasks: TaskStore;
  questions: QuestionStore;
  chatCalls: string[];
  obs?: ObsLog;
  select?: (sql: string) => { columns: string[]; rows: Record<string, unknown>[] };
  usageDaily?: (days: number) => Record<string, unknown>;
}

async function start(feed: Feed, inbox: WakeInbox, harness?: Partial<TestHarness>): Promise<Gateway> {
  const dir = await mkdtemp(path.join(tmpdir(), "gah-gw2-"));
  const tasks = harness?.tasks ?? new TaskStore(path.join(dir, "tasks.json"));
  await tasks.load();
  const questions = harness?.questions ?? new QuestionStore(path.join(dir, "questions.json"));
  await questions.load();
  const chatCalls = harness?.chatCalls ?? [];
  const gw = await startGateway({
    port: 0,
    feed,
    inbox,
    tasks,
    questions,
    obs: harness?.obs,
    handlers: {
      chat: async (text, onDelta) => {
        chatCalls.push(text);
        onDelta("你");
        onDelta("好");
        return { reply: "你好", runId: "chat-run-1" };
      },
      enqueueWake: (source, text, dedupKey) => inbox.enqueue(source, text, undefined, dedupKey),
      status: () => ({ pending: 1, scheduled: 2, tasks: { review: 1 }, questionsPending: 0, memoryLines: 12, model: "test-model", uptimeMs: 5 }),
      runEvents: (runId) =>
        runId === "run-1"
          ? [{ tsMs: 1, type: "run-started", data: { note: 1 } }]
          : [],
      deleteWakes: (ids) => inbox.deleteIds(ids),
      // —— 七栏目管理面（T-115）：plumbing 用假数据，读写落临时目录 ——
      contextList: () => ({
        stats: { windowTokens: 65536, last: null, sessionMessages: 0, compactions: 0 },
        messages: [], memoryFiles: [], spillFiles: [],
      }),
      contextDelete: (kind, key) => ({ deleted: kind === "spill" && key === "x.txt" }),
      contextInject: (text) => ({ injected: text.trim().length > 0 }),
      skillsList: () => ({ skillsRoot: "/tmp", skills: [] }),
      skillsRefresh: async () => ({ skillsRoot: "/tmp", skills: [] }),
      skillContent: (name) => ({ content: name === "digest" ? "---\nname: digest\n---" : "" }),
      toggleSkill: (name, enabled) => ({ ok: name === "digest" && enabled }),
      mcpList: () => ({ servers: [], builtinTools: ["fs"] }),
      toggleTool: (name, enabled) => ({ ok: name === "goodybox_system_info" && enabled }),
      mcpServerUpsert: async (name, data) => ({ ok: Boolean(name) && typeof data.command === "string" }),
      mcpServerDelete: async (name) => ({ ok: name === "gone" }),
      providerGet: () => ({ id: "deepseek", baseURL: "https://api.deepseek.com/v1", apiKey: "sk", model: "deepseek-chat", thinking: "off", contextTokens: 131072, presets: [] }),
      providerSet: (patch) => ({ ok: patch.id === "deepseek" }),
      providerTest: async () => ({ ok: true, reply: "正常" }),
      modelConfigGet: () => ({ thinking: "off", model: "deepseek-chat", preset: "deepseek" }),
      modelConfigSet: (thinking) => ({ ok: ["off", "low", "medium", "high"].includes(thinking) }),
      openDir: (kind) => ({ ok: kind === "skills" || kind === "home" }),
      promptGet: () => ({ persona: "（内置人格）", content: "# AGENTS.md" }),
      promptSave: (text) => ({ saved: text.length > 0, bytes: text.length }),
      scheduleGet: () => ({ builtin: { digestCron: "0 * * * *" }, custom: [] }),
      builtinSet: (patch: Record<string, string>) => ({ written: true, builtin: { ...patch } }),
      customAdd: (name: string, cron: string, prompt: string) => ({ id: "new-1", name, cron, prompt }),
      customUpdate: () => undefined,
      customDelete: () => undefined,
      usageDaily: harness?.usageDaily ?? (() => ({
        days: [],
        today: { day: "1970-01-01", usedCny: 0, requests: 0 },
        budget: { dailyCny: 2 },
        pricing: {},
      })),
      dreamRun: () => ({ ok: true }),
      dreamStatus: () => ({ enabled: false, cron: "30 3 * * *", cursorTsMs: 0, lastRunAtMs: 0, busy: false, backlogChars: 0, latestReport: null }),
      dreamReport: (file) => ({ ok: file === "dream-x.json", error: file === "dream-x.json" ? undefined : "报告不存在或不可读" }),
      queryRuns: () => [{ id: "r1", source: "manual", text: "t", status: "done", createdAtMs: 1, finishedAtMs: 2, reply: "r", error: null }],
      select: harness?.select ?? ((sql: string) => { throw new Error("仅允许单条 SELECT 语句（" + sql.slice(0, 40) + "…）"); }),
    },
  });
  gateways.push(gw);
  return gw;
}

function post(gw: Gateway, path: string, body: unknown, token?: string) {
  return fetch(`http://127.0.0.1:${gw.port}${path}`, {
    method: "POST",
    headers: {
      "content-type": "application/json",
      ...(token ? { authorization: `Bearer ${token}` } : {}),
    },
    body: JSON.stringify(body),
  });
}

describe("gateway", () => {
  it("/health 豁免鉴权；其余无 token 401", async () => {
    const gw = await start(new Feed(), await testInbox());
    const health = await fetch(`http://127.0.0.1:${gw.port}/health`);
    expect(health.status).toBe(200);
    const noAuth = await fetch(`http://127.0.0.1:${gw.port}/feed`);
    expect(noAuth.status).toBe(401);
    const badToken = await post(gw, "/wake", { text: "x" }, "wrong");
    expect(badToken.status).toBe(401);
  });

  it("POST /wake/delete 批量 tombstone；GET /run-events 工作流（鉴权口径同源）", async () => {
    const inbox = await testInbox();
    const gw = await start(new Feed(), inbox);
    const a = await post(gw, "/wake", { source: "manual", text: "甲" }, gw.token);
    const b = await post(gw, "/wake", { source: "manual", text: "乙" }, gw.token);
    const idA = ((await a.json()) as { id: string }).id;
    const idB = ((await b.json()) as { id: string }).id;

    const del = await post(gw, "/wake/delete", { ids: [idA, idB] }, gw.token);
    expect(((await del.json()) as { deleted: number }).deleted).toBe(2);
    expect(inbox.pendingCount()).toBe(0);
    const list = await (await fetch(`http://127.0.0.1:${gw.port}/inbox?token=${gw.token}`)).json();
    expect((list as { items: unknown[] }).items).toHaveLength(0);

    const noIds = await post(gw, "/wake/delete", {}, gw.token);
    expect(noIds.status).toBe(400);

    const ev = await fetch(`http://127.0.0.1:${gw.port}/run-events?runId=run-1&token=${gw.token}`);
    const evBody = (await ev.json()) as { events: unknown[] };
    expect(evBody.events.length).toBeGreaterThan(0);
    const evNoAuth = await fetch(`http://127.0.0.1:${gw.port}/run-events?runId=run-1`);
    expect(evNoAuth.status).toBe(401);
  });

  it("POST /wake 带 dedupKey 幂等：同键未完条目不重复入箱", async () => {
    const inbox = await testInbox();
    const gw = await start(new Feed(), inbox);
    const first = await post(gw, "/wake", { source: "schedule", text: "月报探查", dedupKey: "evt-9" }, gw.token);
    const id1 = ((await first.json()) as { id: string }).id;
    const again = await post(gw, "/wake", { source: "schedule", text: "月报探查", dedupKey: "evt-9" }, gw.token);
    const id2 = ((await again.json()) as { id: string }).id;
    expect(id2).toBe(id1);
    // 完成后同键可再入（新一轮合法）
    await inbox.setStatus(id1, { status: "done" });
    const third = await post(gw, "/wake", { source: "schedule", text: "月报探查", dedupKey: "evt-9" }, gw.token);
    expect(((await third.json()) as { id: string }).id).not.toBe(id1);
  });

  it("GET /query 结构化过滤 + POST /query/select 白名单 plumbing", async () => {
    const { RunDb } = await import("../src/db/db.ts");
    const dir = await mkdtemp(path.join(tmpdir(), "gah-gwq-"));
    const realDb = new RunDb(path.join(dir, "gah.db"));
    realDb.upsertRun({ id: "seed", source: "manual", text: "seed", status: "done",
      createdAtMs: 1, finishedAtMs: 2, reply: "seed-reply", error: null });
    const gw = await start(new Feed(), await testInbox(), {
      select: (sql: string) => realDb.selectReadOnly(sql),
    });
    const q = await fetch(
      `http://127.0.0.1:${gw.port}/query?source=manual&status=done&q=x&limit=5&token=${gw.token}`);
    const body = (await q.json()) as { runs: Array<Record<string, unknown>> };
    expect(body.runs).toEqual([{ id: "r1", source: "manual", text: "t", status: "done", createdAtMs: 1, finishedAtMs: 2, reply: "r", error: null }]);
    const sel = await post(gw, "/query/select", { sql: "SELECT id, reply FROM runs" }, gw.token);
    const selBody = (await sel.json()) as { columns: string[]; rows: Array<Record<string, unknown>> };
    expect(selBody.columns).toEqual(["id", "reply"]);
    expect(selBody.rows[0]).toEqual({ id: "seed", reply: "seed-reply" });
    const bad = await post(gw, "/query/select", { sql: "DELETE FROM runs" }, gw.token);
    expect(bad.status).toBe(400);
  });

  it("GET /status 状态看板（用户知情权）", async () => {
    const gw = await start(new Feed(), await testInbox());
    const resp = await fetch(`http://127.0.0.1:${gw.port}/status?token=${gw.token}`);
    const st = (await resp.json()) as Record<string, unknown>;
    expect(st.pending).toBe(1);
    expect(st.scheduled).toBe(2);
    expect(st.memoryLines).toBe(12);
    expect(st.model).toBe("test-model");
    const noAuth = await fetch(`http://127.0.0.1:${gw.port}/status`);
    expect(noAuth.status).toBe(401);
  });

  it("GET / 伺服三视图单页（页面零数据，API 另行鉴权）", async () => {
    const gw = await start(new Feed(), await testInbox());
    const resp = await fetch(`http://127.0.0.1:${gw.port}/`);
    expect(resp.status).toBe(200);
    expect(resp.headers.get("content-type")).toContain("text/html");
    const html = await resp.text();
    expect(html).toContain("GAH 管家");
    expect(html).toContain("/events");
  });

  it("POST /wake 入收件箱并回 id；空 text 400", async () => {
    const inbox = await testInbox();
    const gw = await start(new Feed(), inbox);
    const ok = await post(gw, "/wake", { source: "manual", text: "看看日历" }, gw.token);
    expect(ok.status).toBe(200);
    const body = (await ok.json()) as { accepted: boolean; id: string };
    expect(body.accepted).toBe(true);
    const item = inbox.takeNextPending(); // 取即认领（批 1-1）：一次取件
    expect(item?.text).toBe("看看日历");
    expect(item?.source).toBe("manual");

    const empty = await post(gw, "/wake", { text: "   " }, gw.token);
    expect(empty.status).toBe(400);
  });

  it("GET /feed 回放已发布事件（token 经 query 也认）", async () => {
    const feed = new Feed();
    feed.publish("run-started", "run-1", { note: "一" });
    feed.publish("run-finished", "run-1", { reply: "办完了" });
    const gw = await start(feed, await testInbox());
    const resp = await fetch(`http://127.0.0.1:${gw.port}/feed?limit=10&token=${gw.token}`);
    const body = (await resp.json()) as { events: Array<{ type: string }> };
    expect(body.events.map((e) => e.type)).toEqual(["run-started", "run-finished"]);
  });

  it("GET /inbox：收件表全量可见（来源/内容/状态），超长文本截断", async () => {
    const inbox = await testInbox();
    await inbox.enqueue("manual", "看看今天日历");
    await inbox.enqueue("schedule", "长".repeat(5000));
    const gw = await start(new Feed(), inbox);
    const resp = await fetch(`http://127.0.0.1:${gw.port}/inbox?token=${gw.token}`);
    const body = (await resp.json()) as {
      items: Array<{ source: string; text: string; status: string }>;
    };
    expect(body.items).toHaveLength(2);
    const manual = body.items.find((i) => i.source === "manual")!;
    expect(manual.text).toBe("看看今天日历");
    expect(manual.status).toBe("pending");
    const long = body.items.find((i) => i.source === "schedule")!;
    expect(long.text.length).toBeLessThan(5000);
    expect(long.text.endsWith("…[截断]")).toBe(true);
  });

  it("七栏目管理面 plumbing：上下文/技能/MCP/提示词端点（T-115）", async () => {
    const gw = await start(new Feed(), await testInbox());
    const get = async (p: string) =>
      (await fetch(`http://127.0.0.1:${gw.port}${p}&token=${gw.token}`)).json() as Promise<Record<string, unknown>>;
    const send = async (p: string, body: unknown) =>
      (await post(gw, p, body, gw.token)).json() as Promise<Record<string, unknown>>;
    // 上下文列表/删除/注入
    const ctx = (await get("/context?")) as {
      stats: { windowTokens: number }; messages: unknown[]; memoryFiles: unknown[];
    };
    expect(ctx.stats.windowTokens).toBe(65536);
    expect(await send("/context/delete", { kind: "spill", key: "x.txt" })).toEqual({ deleted: true });
    expect(await send("/context/delete", { kind: "memory", key: "../escape" })).toEqual({ deleted: false });
    expect(await send("/context/inject", { text: "注入一条上下文" })).toEqual({ injected: true });
    // 技能/MCP 开关
    expect(await send("/skills/toggle", { name: "digest", enabled: true })).toEqual({ ok: true });
    expect((await get("/skills?")).skills).toBeDefined();
    expect((await get("/skill-content?name=digest")).content).toContain("digest");
    expect(await send("/skills/toggle", { name: "nope", enabled: true })).toEqual({ ok: false });
    expect(await send("/mcp/toggle", { name: "goodybox_system_info", enabled: true })).toEqual({ ok: true });
    const mcp = (await get("/mcp?")) as { servers: unknown[] };
    expect(Array.isArray(mcp.servers)).toBe(true);
    // 提示词双层（persona 固定层+AGENTS.md 个性化层）与思考强度/打开文件夹
    const prompt = (await get("/prompt?")) as { persona: string; content: string };
    expect(prompt.persona).toBe("（内置人格）");
    expect(prompt.content).toBe("# AGENTS.md");
    expect(await send("/prompt", { text: "新的提示词" })).toEqual({ saved: true, bytes: 5 });
    expect((await get("/model-config?")).thinking).toBe("off");
    expect(await send("/model-config", { thinking: "high" })).toEqual({ ok: true });
    expect(await send("/model-config", { thinking: "nope" })).toEqual({ ok: false });
    expect(await send("/open-dir", { kind: "skills" })).toEqual({ ok: true });
    const noAuth = await fetch(`http://127.0.0.1:${gw.port}/prompt`);
    expect(noAuth.status).toBe(401);
  });

  it("GET /inbox 分页条件查询：四维过滤+切片+active 置顶；tombstone 不计", async () => {
    const inbox = await testInbox();
    // 时钟粒度防护：逐条间隔 25ms，保证 createdAtMs 严格递增（排序/时间窗断言不闪失）
    await inbox.enqueue("manual", "A 搜索日历");
    await new Promise((r) => setTimeout(r, 25));
    await inbox.enqueue("schedule", "B 归纳 goodybox 活动记录");
    await new Promise((r) => setTimeout(r, 25));
    await inbox.enqueue("task:xyz", "C 任务文本");
    await new Promise((r) => setTimeout(r, 25));
    const beforePending = Date.now();
    await inbox.enqueue("manual", "D 提醒喝水");
    await new Promise((r) => setTimeout(r, 25));
    await inbox.enqueue("schedule", "E 记录归纳");
    // 状态铺设：前两条 done、C failed、D/E 保持 pending（active 层）
    const all = inbox.all();
    await inbox.setStatus(all[0].id, { status: "done" });
    await inbox.setStatus(all[1].id, { status: "done" });
    await inbox.setStatus(all[2].id, { status: "failed" });
    const gw = await start(new Feed(), inbox);
    const get = async (qs: string) =>
      (await (
        await fetch(`http://127.0.0.1:${gw.port}/inbox?${qs}&token=${gw.token}`)
      ).json()) as {
        total: number; page: number; pageSize: number;
        items: Array<{ id: string; source: string; status: string; text: string }>;
      };

    // 切片 + 排序：D/E（active 置顶，新→旧）→ C/B/A（终态，新→旧）
    const p1 = await get("page=1&pageSize=2");
    expect(p1.total).toBe(5);
    expect(p1.page).toBe(1);
    expect(p1.pageSize).toBe(2);
    expect(p1.items.map((i) => i.text[0])).toEqual(["E", "D"]);
    const p2 = await get("page=2&pageSize=2");
    expect(p2.items.map((i) => i.text[0])).toEqual(["C", "B"]);
    const beyond = await get("page=99&pageSize=2");
    expect(beyond.items).toHaveLength(0);
    expect(beyond.total).toBe(5);

    // 状态过滤
    const done = await get("status=done");
    expect(done.total).toBe(2);
    expect(done.items.map((i) => i.text[0])).toEqual(["B", "A"]);
    // 来源过滤：精确 + 前缀（task:xyz 归入 task 一档）
    const manual = await get("source=manual");
    expect(manual.total).toBe(2);
    const task = await get("source=task");
    expect(task.total).toBe(1);
    expect(task.items[0].source).toBe("task:xyz");
    // 文本包含（大小写不敏感）
    const q = await get("q=GOODYBOX");
    expect(q.total).toBe(1);
    expect(q.items[0].text).toContain("goodybox");
    // 时间窗：fromMs 落在 D 入箱前 → 只剩 D/E；未来窗口 → 空
    const win = await get(`fromMs=${beforePending}`);
    expect(win.total).toBe(2);
    const future = await get(`fromMs=${Date.now() + 60000}`);
    expect(future.total).toBe(0);
    expect(future.items).toHaveLength(0);
    // 组合过滤 + tombstone 不计入 total
    const idE = inbox.all()[4].id;
    await inbox.deleteIds([idE]);
    const afterDel = await get("source=schedule&pageSize=20");
    expect(afterDel.total).toBe(1);
    expect(afterDel.items[0].text[0]).toBe("B");
  });

  it("GET /obs：统计快照（工具/调度/明细/事件）；未接 obs 回空快照不 500", async () => {
    // 订阅先于发布（main 装配同序），否则首事件漏账
    const feed = new Feed();
    const dir = await mkdtemp(path.join(tmpdir(), "gah-obs-gw-"));
    const obs = new ObsLog(path.join(dir, "obs"));
    obs.load();
    feed.subscribe((e) => obs.record(e));
    feed.publish("tool-call", "r1", { turn: 1, name: "goodybox_todo_list", arguments: "{}" });
    feed.publish("tool-result", "r1", { turn: 1, name: "goodybox_todo_list", result: "[]" });

    const gw = await start(feed, await testInbox(), { obs });
    const resp = await fetch(`http://127.0.0.1:${gw.port}/obs?token=${gw.token}`);
    const snap = (await resp.json()) as {
      tools: Array<{ name: string; calls: number }>;
      schedules: unknown[];
      calls: unknown[];
      events: unknown[];
    };
    expect(snap.tools[0]).toMatchObject({ name: "goodybox_todo_list", calls: 1 });
    expect(snap.calls).toHaveLength(2);
    expect(snap.events.length).toBeGreaterThanOrEqual(2);

    const bare = await start(new Feed(), await testInbox());
    const empty = (await (
      await fetch(`http://127.0.0.1:${bare.port}/obs?token=${bare.token}`)
    ).json()) as { tools: unknown[] };
    expect(empty.tools).toEqual([]);
  });

  it("SSE /events?replay=0：不回放历史，只推连接后的新事件", async () => {
    const feed = new Feed();
    feed.publish("run-started", "run-1");
    const gw = await start(feed, await testInbox());
    const resp = await fetch(
      `http://127.0.0.1:${gw.port}/events?token=${gw.token}&replay=0`,
    );
    const reader = resp.body!.getReader();
    const decoder = new TextDecoder();
    let buffer = "";
    const readFrame = async (): Promise<string> => {
      for (;;) {
        const nl = buffer.indexOf("\n\n");
        if (nl >= 0) {
          const frame = buffer.slice(0, nl);
          buffer = buffer.slice(nl + 2);
          return frame;
        }
        const { done, value } = await reader.read();
        if (done) throw new Error("stream ended");
        buffer += decoder.decode(value, { stream: true });
      }
    };
    await readFrame(); // retry 行
    feed.publish("run-finished", "run-1");
    const live = JSON.parse((await readFrame()).replace(/^data: /, "")) as { type: string };
    expect(live.type).toBe("run-finished"); // 不应有 run-started 回放帧
    await reader.cancel();
  });

  it("SSE /events：先回放近期事件，再实时推送新事件", async () => {
    const feed = new Feed();
    feed.publish("run-started", "run-1");
    const gw = await start(feed, await testInbox());
    const resp = await fetch(`http://127.0.0.1:${gw.port}/events?token=${gw.token}`);
    expect(resp.headers.get("content-type")).toContain("text/event-stream");

    const reader = resp.body!.getReader();
    const decoder = new TextDecoder();
    let buffer = "";
    const readFrame = async (): Promise<string> => {
      for (;;) {
        const nl = buffer.indexOf("\n\n");
        if (nl >= 0) {
          const frame = buffer.slice(0, nl);
          buffer = buffer.slice(nl + 2);
          return frame;
        }
        const { done, value } = await reader.read();
        if (done) throw new Error("stream ended");
        buffer += decoder.decode(value, { stream: true });
      }
    };
    await readFrame(); // retry 行
    const replay = JSON.parse((await readFrame()).replace(/^data: /, "")) as { type: string };
    expect(replay.type).toBe("run-started");

    feed.publish("run-finished", "run-1"); // 连接后实时推送
    const live = JSON.parse((await readFrame()).replace(/^data: /, "")) as { type: string };
    expect(live.type).toBe("run-finished");
    await reader.cancel();
  });

  it("POST /chat 流式回增量与 done，正文送入 chat handler", async () => {
    const chatCalls: string[] = [];
    const gw = await start(new Feed(), await testInbox(), { chatCalls });
    const resp = await post(gw, "/chat", { text: "打个招呼" }, gw.token);
    expect(resp.headers.get("content-type")).toContain("text/event-stream");
    const raw = await resp.text();
    expect(raw).toContain('"type":"delta"');
    expect(raw).toContain("你好");
    expect(raw).toContain('"type":"done"');
    expect(raw).toContain("chat-run-1");
    expect(chatCalls).toEqual(["打个招呼"]);
  });

  it("POST /task/create 入任务表（accepted）并按 task:<id> 唤醒；confirm 置 done", async () => {
    const inbox = await testInbox();
    const dir = await mkdtemp(path.join(tmpdir(), "gah-gw3-"));
    const tasks = new TaskStore(path.join(dir, "tasks.json"));
    await tasks.load();
    const gw = await start(new Feed(), inbox, { tasks });

    const created = await post(
      gw,
      "/task/create",
      { title: "整理周报", detail: "汇总本周活动" },
      gw.token,
    );
    const body = (await created.json()) as {
      accepted: boolean;
      task: { id: string; status: string };
    };
    expect(body.accepted).toBe(true);
    expect(body.task.status).toBe("accepted");
    // 唤醒入箱：source=task:<id>，正文带任务框架
    const item = inbox.takeNextPending()!;
    expect(item.source).toBe(`task:${body.task.id}`);
    expect(item.text).toContain("整理周报");
    expect(item.text).toContain(body.task.id.slice(0, 8));

    // 状态推进与确认
    await tasks.setStatus(body.task.id, "review", { result: "做完了" });
    const confirmed = await post(gw, "/task/confirm", { id: body.task.id }, gw.token);
    expect(((await confirmed.json()) as { ok: boolean }).ok).toBe(true);
    expect(tasks.get(body.task.id)?.status).toBe("done");

    const list = await fetch(`http://127.0.0.1:${gw.port}/tasks?token=${gw.token}`);
    const listBody = (await list.json()) as { tasks: Array<{ status: string }> };
    expect(listBody.tasks[0].status).toBe("done");
  });

  it("POST /question/answer 置已答并回注新 wake；未知 id 404", async () => {
    const inbox = await testInbox();
    const dir = await mkdtemp(path.join(tmpdir(), "gah-gw4-"));
    const questions = new QuestionStore(path.join(dir, "questions.json"));
    await questions.load();
    const gw = await start(new Feed(), inbox, { questions });
    const q = await questions.ask("选 A 还是 B？", "ctx");

    const answered = await post(gw, "/question/answer", { id: q.id, answer: "选 B" }, gw.token);
    expect(((await answered.json()) as { accepted: boolean }).accepted).toBe(true);
    expect(questions.get(q.id)?.status).toBe("answered");
    const item = inbox.takeNextPending()!;
    expect(item.source).toBe("answer");
    expect(item.text).toContain("选 B");

    const missing = await post(gw, "/question/answer", { id: "nope", answer: "x" }, gw.token);
    expect(missing.status).toBe(404);
  });
});

// ---- T-120 新端点（工单批1-3）：自定义 server CRUD / 模块启停 / provider
// 读写 / provider/test 参数校验 / 自定义任务 CRUD+上限。
// 有状态桩逐条对齐 main.ts 装配口径（main.ts 不在可导入面，端点契约以
// 「网关 plumbing + 同口径桩」锁定）；自定义任务直连真 UserTaskStore
//（CRON 校验与 20 条上限走真实现）。----
describe("gateway T-120 管理面", () => {
  async function startT120(): Promise<Gateway> {
    // 用户自定义 server 表（校验口径对齐 main.ts upsertUserServer）
    const servers = new Map<string, Record<string, unknown>>([
      ["init", { command: "C:\\x\\init.exe", enabled: true }],
    ]);
    const providerState: Record<string, unknown> = {
      id: "deepseek",
      baseURL: "https://api.deepseek.com/v1",
      apiKey: "sk-old",
      model: "deepseek-chat",
      thinking: "off",
      contextTokens: 131072,
    };
    const dir = await mkdtemp(path.join(tmpdir(), "gah-t120-"));
    const userTasks = new UserTaskStore(path.join(dir, "user-tasks.json"));
    userTasks.load();
    const gw = await startGateway({
      port: 0,
      feed: new Feed(),
      inbox: await testInbox(),
      tasks: new TaskStore(path.join(dir, "tasks.json")),
      questions: new QuestionStore(path.join(dir, "questions.json")),
      handlers: {
        chat: async () => ({ reply: "", runId: "r" }),
        enqueueWake: async () => ({ id: "w" }),
        status: () => ({}),
        contextList: () => ({}),
        contextDelete: () => ({ deleted: false }),
        contextInject: () => ({ injected: false }),
        skillsList: () => ({}),
        skillsRefresh: async () => ({}),
        skillContent: () => ({ content: "" }),
        toggleSkill: () => ({ ok: false }),
        mcpList: () => ({
          servers: [...servers.entries()].map(([key, s]) => ({ key, kind: "user", ...s })),
          builtinTools: [],
        }),
        toggleTool: () => ({ ok: false }),
        mcpServerUpsert: async (name, data) => {
          // 校验口径逐条对齐 admin/mcpAdmin.ts upsertUserServer：name 形状 + command 必填，
          // 不查路径存在性（连接失败由 hub 记 failed）；args/env 过滤非字符串与空串项
          const key = (name ?? "").trim();
          const command = typeof data.command === "string" ? data.command.trim() : "";
          if (!key || /[\\/:*?"<>|]/.test(key)) return { ok: false, error: "名称必填且不得含路径分隔符" };
          if (!command) return { ok: false, error: "command 必填（stdio 启动命令）" };
          const args = Array.isArray(data.args)
            ? (data.args as unknown[]).filter((a): a is string => typeof a === "string" && a.trim() !== "")
            : undefined;
          let env: Record<string, string> | undefined;
          if (data.env && typeof data.env === "object") {
            env = {};
            for (const [k, v] of Object.entries(data.env as Record<string, unknown>)) {
              if (typeof k === "string" && k && typeof v === "string") env[k] = v;
            }
            if (Object.keys(env).length === 0) env = undefined;
          }
          servers.set(key, {
            command,
            ...(args && args.length > 0 ? { args } : {}),
            ...(env ? { env } : {}),
            enabled: data.enabled !== false,
          });
          return { ok: true };
        },
        mcpServerDelete: async (name) => ({ ok: servers.delete(name) }),
        providerGet: () => ({ ...providerState, presets: [] }),
        providerSet: (patch) => {
          // 校验口径对齐 main.ts providerSet：预设 id 白名单 + 各字段形状
          const id = typeof patch.id === "string" && ["deepseek", "glm", "openai", "custom"].includes(patch.id)
            ? patch.id
            : null;
          if (!id) return { ok: false, error: "预设 id 非法（deepseek/glm/openai/custom）" };
          const baseURL = typeof patch.baseURL === "string" ? patch.baseURL.trim() : "";
          if (!/^https?:\/\/.+/.test(baseURL)) return { ok: false, error: "Base URL 需为 http(s) 地址" };
          const model = typeof patch.model === "string" ? patch.model.trim() : "";
          if (!model) return { ok: false, error: "模型名必填" };
          if (typeof patch.apiKey !== "string") return { ok: false, error: "apiKey 必填（可为空串）" };
          const contextTokens = Number(patch.contextTokens);
          if (!Number.isFinite(contextTokens) || contextTokens < 4096 || contextTokens > 10_000_000)
            return { ok: false, error: "上下文上限需为 4096~10000000 的数值" };
          const thinking =
            typeof patch.thinking === "string" && ["off", "low", "medium", "high"].includes(patch.thinking)
              ? patch.thinking
              : providerState.thinking;
          Object.assign(providerState, {
            id,
            baseURL,
            model,
            apiKey: patch.apiKey,
            contextTokens,
            thinking,
          });
          return { ok: true };
        },
        providerTest: async (patch) => {
          // 仅参数校验分支（不发起真实网络调用）；口径对齐 main.ts providerTest
          const baseURL = typeof patch.baseURL === "string" && patch.baseURL.trim() ? patch.baseURL.trim() : "";
          if (!/^https?:\/\/.+/.test(baseURL)) return { ok: false, error: "Base URL 非法" };
          const apiKey = typeof patch.apiKey === "string" ? patch.apiKey : "";
          if (!apiKey.trim()) return { ok: false, error: "API Key 为空" };
          const model = typeof patch.model === "string" ? patch.model.trim() : "";
          if (!model) return { ok: false, error: "模型名为空" };
          return { ok: true, reply: "（测试桩，不联网）" };
        },
        modelConfigGet: () => ({}),
        modelConfigSet: () => ({ ok: false }),
        openDir: () => ({ ok: false }),
        promptGet: () => ({}),
        promptSave: () => ({ saved: false, bytes: 0 }),
        runEvents: () => [],
        deleteWakes: async () => 0,
        queryRuns: () => [],
        select: () => ({ columns: [], rows: [] }),
        scheduleGet: () => ({
          builtin: { digestCron: "0 * * * *" },
          custom: userTasks.all() as unknown[],
        }),
        builtinSet: (patch) => ({ written: true, builtin: { ...patch } }),
        customAdd: (name, cron, prompt) => userTasks.add(name, cron, prompt), // 真 store：CRON/上限真校验
        customUpdate: (id, patch) => userTasks.update(id, patch),
        customDelete: (id) => userTasks.remove(id),
        usageDaily: () => ({ days: [], today: { day: "", usedCny: 0, requests: 0 }, budget: { dailyCny: 2 }, pricing: {} }),
        dreamRun: () => ({ ok: true }),
        dreamStatus: () => ({ enabled: false }),
        dreamReport: () => ({ ok: false, error: "报告不存在或不可读" }),
      },
    });
    gateways.push(gw);
    return gw;
  }

  const getJson = async <T>(gw: Gateway, p: string): Promise<T> =>
    (await fetch(`http://127.0.0.1:${gw.port}${p}${p.includes("?") ? "&" : "?"}token=${gw.token}`)).json() as Promise<T>;

  it("POST /mcp/servers 新增落库（env/args 原样保留）；非法载荷按代码口径拒绝", async () => {
    const gw = await startT120();
    const ok = await post(gw, "/mcp/servers", {
      name: "echo",
      command: process.execPath,
      args: ["helper.mjs", "--quiet"],
      env: { ECHO_TOKEN: "secret123" },
    }, gw.token);
    expect(ok.status).toBe(200);
    expect(((await ok.json()) as { ok: boolean }).ok).toBe(true);
    const stored = (await getJson<{ servers: Array<Record<string, unknown>> }>(gw, "/mcp"))
      .servers.find((s) => s.key === "echo");
    expect(stored).toMatchObject({
      command: process.execPath,
      args: ["helper.mjs", "--quiet"],
      env: { ECHO_TOKEN: "secret123" }, // env 注入字段原样保留（机密通道）
      enabled: true, // 缺省启用
    });

    // 网关层只硬校验 name；command 校验在装配层，语义为 200+ok:false 而非 4xx
    const noName = await post(gw, "/mcp/servers", { command: "x" }, gw.token);
    expect(noName.status).toBe(400); // name required
    const badName = await post(gw, "/mcp/servers", { name: "a/b", command: "x" }, gw.token);
    expect(((await badName.json()) as { ok: boolean; error: string }).error).toContain("名称必填");
    const noCommand = await post(gw, "/mcp/servers", { name: "ghost" }, gw.token);
    expect(((await noCommand.json()) as { ok: boolean; error: string }).error).toContain("command 必填");
    // 实际校验口径：不查路径存在性——不存在的命令路径照样接受（连接失败由 hub 记 failed）
    const ghost = await post(gw, "/mcp/servers", { name: "ghost", command: "C:\\no\\such\\tool.exe" }, gw.token);
    expect(((await ghost.json()) as { ok: boolean }).ok).toBe(true);
  });

  it("POST /mcp/servers 全空串 args：[\"\"] 过滤后存档读回 []（args 键省略，不落垃圾）", async () => {
    const gw = await startT120();
    const empty = await post(gw, "/mcp/servers", { name: "noargs", command: "C:\\x\\a.exe", args: [""] }, gw.token);
    expect(((await empty.json()) as { ok: boolean }).ok).toBe(true);
    const stored = (await getJson<{ servers: Array<Record<string, unknown>> }>(gw, "/mcp"))
      .servers.find((s) => s.key === "noargs");
    expect(stored?.args ?? []).toEqual([]);
  });

  it("POST /mcp/servers 混合空串 args：[\"-v\", \"\"] 只剔空项，读回 [\"-v\"]", async () => {
    const gw = await startT120();
    const mixed = await post(gw, "/mcp/servers", { name: "mixed", command: "C:\\x\\b.exe", args: ["-v", ""] }, gw.token);
    expect(((await mixed.json()) as { ok: boolean }).ok).toBe(true);
    const stored = (await getJson<{ servers: Array<Record<string, unknown>> }>(gw, "/mcp"))
      .servers.find((s) => s.key === "mixed");
    expect(stored?.args).toEqual(["-v"]);
  });

  it("enabled 切换 + POST /mcp/servers/delete 删除后 GET 不复现", async () => {
    const gw = await startT120();
    const listServers = async () =>
      (await getJson<{ servers: Array<{ key: string; enabled?: boolean }> }>(gw, "/mcp")).servers;
    const off = await post(gw, "/mcp/servers", { name: "init", command: "C:\\x\\init.exe", enabled: false }, gw.token);
    expect(((await off.json()) as { ok: boolean }).ok).toBe(true);
    expect((await listServers()).find((x) => x.key === "init")?.enabled).toBe(false);

    const del = await post(gw, "/mcp/servers/delete", { name: "init" }, gw.token);
    expect(((await del.json()) as { ok: boolean }).ok).toBe(true);
    expect((await listServers()).some((x) => x.key === "init")).toBe(false);
    // 重复删除同一 name：ok:false（不存在即拒绝）
    const delAgain = await post(gw, "/mcp/servers/delete", { name: "init" }, gw.token);
    expect(((await delAgain.json()) as { ok: boolean }).ok).toBe(false);
  });

  it("GET/POST /provider 读出→改→写→再读一致；非法预设 id 拒绝", async () => {
    const gw = await startT120();
    const before = await getJson<Record<string, unknown>>(gw, "/provider");
    expect(before).toMatchObject({ id: "deepseek", model: "deepseek-chat", thinking: "off" });

    const resp = await post(gw, "/provider", {
      id: "glm",
      baseURL: "https://open.bigmodel.cn/api/paas/v4",
      apiKey: "sk-new",
      model: "glm-4-flash",
      contextTokens: 128000,
      thinking: "high",
    }, gw.token);
    expect(((await resp.json()) as { ok: boolean }).ok).toBe(true);
    expect(await getJson<Record<string, unknown>>(gw, "/provider")).toMatchObject({
      id: "glm",
      baseURL: "https://open.bigmodel.cn/api/paas/v4",
      apiKey: "sk-new",
      model: "glm-4-flash",
      contextTokens: 128000,
      thinking: "high",
    });

    const bad = await post(gw, "/provider", { id: "nope", baseURL: "http://x", model: "m", apiKey: "", contextTokens: 131072 }, gw.token);
    expect(((await bad.json()) as { ok: boolean; error: string }).error).toContain("预设 id 非法");
  });

  it("POST /provider/test 参数校验分支（不发起真实网络调用）；坏 JSON 400", async () => {
    const gw = await startT120();
    const send = (body: unknown) => post(gw, "/provider/test", body, gw.token);
    const errorOf = async (body: unknown) =>
      ((await (await send(body)).json()) as { ok: boolean; error?: string }).error ?? "";
    expect(await errorOf({ baseURL: "ftp://x", apiKey: "k", model: "m" })).toContain("Base URL");
    expect(await errorOf({ baseURL: "http://127.0.0.1:9/v1", apiKey: "   ", model: "m" })).toContain("API Key");
    expect(await errorOf({ baseURL: "http://127.0.0.1:9/v1", apiKey: "k", model: "" })).toContain("模型名");
    // 参数全合法 → 桩回 ok（真实网络调用不在本测试射程）
    expect(((await (await send({ baseURL: "http://127.0.0.1:9/v1", apiKey: "k", model: "m" })).json()) as { ok: boolean }).ok).toBe(true);
    // 网关层失败分支：body 非合法 JSON → 400
    const malformed = await fetch(`http://127.0.0.1:${gw.port}/provider/test`, {
      method: "POST",
      headers: { authorization: `Bearer ${gw.token}`, "content-type": "application/json" },
      body: "{not json",
    });
    expect(malformed.status).toBe(400);
  });

  it("/schedule 自定义任务：合法 CRON 建单/非法 CRON 拒/启停删/上限 20（真 UserTaskStore）", async () => {
    const gw = await startT120();
    const getSchedule = async () =>
      await getJson<{ custom: Array<{ id: string; name: string; cron: string; prompt: string; enabled: boolean }> }>(gw, "/schedule");
    // 合法 CRON 新建成功并落库
    const add = await post(gw, "/schedule/custom", { name: "月报探查", cron: "*/5 * * * *", prompt: "写月报" }, gw.token);
    expect(add.status).toBe(200);
    const { task } = (await add.json()) as { task: { id: string } };
    expect(task.id).toBeTruthy();
    expect((await getSchedule()).custom[0]).toMatchObject({
      name: "月报探查",
      cron: "*/5 * * * *",
      prompt: "写月报",
      enabled: true,
    });
    // 非法 CRON（分钟/小时越界）被拒（真 store 抛错 → 网关 400）
    const badCron = await post(gw, "/schedule/custom", { name: "x", cron: "99 99 * * *", prompt: "p" }, gw.token);
    expect(badCron.status).toBe(400);
    // 缺字段被拒
    expect((await post(gw, "/schedule/custom", { name: "x", cron: "0 * * * *" }, gw.token)).status).toBe(400);
    // 停用（update patch.enabled）
    const upd = await post(gw, "/schedule/custom/update", { id: task.id, patch: { enabled: false } }, gw.token);
    expect(((await upd.json()) as { ok: boolean }).ok).toBe(true);
    expect((await getSchedule()).custom[0].enabled).toBe(false);
    // update 改非法 CRON 同样拒绝
    expect((await post(gw, "/schedule/custom/update", { id: task.id, patch: { cron: "99 99 * * *" } }, gw.token)).status).toBe(400);
    // 上限 20：再建 19 条到满，第 21 条被拒
    for (let i = 0; i < 19; i++) {
      const r = await post(gw, "/schedule/custom", { name: `t${i}`, cron: "0 0 * * *", prompt: "p" }, gw.token);
      expect(r.status).toBe(200);
    }
    expect((await getSchedule()).custom).toHaveLength(20);
    const over = await post(gw, "/schedule/custom", { name: "over", cron: "0 0 * * *", prompt: "p" }, gw.token);
    expect(over.status).toBe(400);
    expect(((await over.json()) as { error: string }).error).toContain("上限 20");
    // 删除后不复现
    const del = await post(gw, "/schedule/custom/delete", { id: task.id }, gw.token);
    expect(((await del.json()) as { ok: boolean }).ok).toBe(true);
    expect((await getSchedule()).custom.some((t) => t.id === task.id)).toBe(false);
  });
});

// ---- 批 5 追加（只追加不改既有）：路由注册表化等价保护 + safeName 加固
// 矩阵 + token 鉴权回归。buildRoutes/safeName 经动态 import 引入，不动文
// 件头部 import 区（工单纪律：本文件 diff 只允许末尾追加）。----
describe("gateway 批5：路由注册表与 safeName 加固", () => {
  it("safeName 加固矩阵：盘符/ADS、保留设备名拒；正常名放行；既有穿越语义回归", async () => {
    const { safeName } = await import("../src/gateway/server.ts");
    // 新增拒绝面①：含冒号一律拒（盘符 C:name / NTFS ADS file:stream 形态）
    expect(safeName("C:x")).toBeNull();
    expect(safeName("file:stream")).toBeNull();
    // 新增拒绝面②：Windows 保留设备名（按扩展名前主干判断，大小写不敏感）
    expect(safeName("con")).toBeNull();
    expect(safeName("CON.txt")).toBeNull();
    expect(safeName("nul")).toBeNull();
    // 主干判断不误伤：主干非保留名原样通过（con-x ≠ con）
    expect(safeName("con-x.txt")).toBe("con-x.txt");
    // 正常文件/目录名原样通过（既有放行行为不变）
    expect(safeName("正常.md")).toBe("正常.md");
    expect(safeName("a b.txt")).toBe("a b.txt");
    // 既有语义回归：路径穿越形态照旧拒绝
    expect(safeName("..")).toBeNull();
    expect(safeName("a/b")).toBeNull();
  });

  it("路由注册表完整性：49 条无重复 method+path 键；POST 全部显式 bodyLimit（null=显式无体）；豁免仅 / 与 /health", async () => {
    const { buildRoutes } = await import("../src/gateway/server.ts");
    // 枚举注册表不触达 handler/deps，空壳强转即可（方法签名按 buildRoutes 推导）
    const routes = buildRoutes(
      { feed: {}, inbox: {}, tasks: {}, questions: {}, handlers: {} } as Parameters<typeof buildRoutes>[0],
    );
    expect(routes).toHaveLength(76); // 批 3 +/usage/daily；批 4 +dream 三端点；goodybox-cli 切换 -/mcp/module；网页改造批 +/ui/theme；内置域 CLI 门禁 +/cli/tools·/cli/toggle；个人知识库与记忆治理 +11 端点；Always-On 守护 +3 端点；分支会话树与 Hooks +4 端点；历史回放/试跑/剪藏/安全规则预设 +4 端点；拖放导入与离线会议纪要 +5 端点
    const keys = routes.map((r) => `${r.method} ${r.path}`);
    expect(new Set(keys).size).toBe(keys.length); // 无重复 method+path
    // 每个 POST 条目显式登记 bodyLimit：number=读体上限；null=显式无体标注
    const posts = routes.filter((r) => r.method === "POST");
    expect(posts.length).toBeGreaterThan(0);
    for (const r of posts) expect(r.bodyLimit).not.toBeUndefined();
    // 鉴权豁免恰好是 / 与 /health（其余全部 auth）
    const open = routes.filter((r) => !r.auth).map((r) => `${r.method} ${r.path}`).sort();
    expect(open).toEqual(["GET /", "GET /health"]);
    // SSE 长连接端点在册（分发器不干预流语义）
    expect(keys).toContain("POST /chat");
    expect(keys).toContain("GET /events");
    expect(keys).toContain("GET /run-events");
  });

  it("鉴权回归：无 token 访问非 /health 端点 → 401 unauthorized", async () => {
    const gw = await start(new Feed(), await testInbox());
    const noAuth = await fetch(`http://127.0.0.1:${gw.port}/schedule`);
    expect(noAuth.status).toBe(401);
    expect(((await noAuth.json()) as { error: string }).error).toBe("unauthorized");
  });
});

// ---- 批 2 追加（T-128）：通用分发器 headersSent 盲区收口。不新增注册路由
//（注册表 43 条不动）：「写头后抛错」经 /events 注入 feed.recent 抛错复现
//（SSE 先 writeHead 再迭代回放，正是工单点名的盲区形态）；「未写头抛错」
// 经 /status 注入 handlers.status 抛错复现。----
describe("gateway 批2：分发器错误收口（headersSent 盲区）", () => {
  afterEach(() => {
    vi.restoreAllMocks();
  });

  it("handler 写头后抛错（/events 回放抛错）：留痕、连接收口、进程不崩、后续请求照常", async () => {
    const feed = new Feed();
    feed.recent = () => {
      throw new Error("sse-boom");
    };
    const errSpy = vi.spyOn(console, "error").mockImplementation(() => {});
    const gw = await start(feed, await testInbox());
    const resp = await fetch(`http://127.0.0.1:${gw.port}/events?token=${gw.token}`);
    expect(resp.status).toBe(200); // 头已发出状态定格，不得再尝试 400
    expect(resp.headers.get("content-type")).toContain("text/event-stream");
    expect(await resp.text()).toBe("retry: 3000\n\n"); // 抛错点即收口（旧实现此处悬挂）
    expect(errSpy).toHaveBeenCalled(); // catch 内留痕
    expect(String(errSpy.mock.calls.at(-1)?.[0])).toContain("写头后抛错");
    // 进程存活：同 server 后续请求照常（旧实现此处已成 unhandled rejection 掀翻侧车）
    const health = await fetch(`http://127.0.0.1:${gw.port}/health`);
    expect(health.status).toBe(200);
  });

  it("handler 未写头抛错（/status 注入抛错）→ 仍回既有 400 形态", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-gwerr-"));
    const tasks = new TaskStore(path.join(dir, "tasks.json"));
    await tasks.load();
    const questions = new QuestionStore(path.join(dir, "questions.json"));
    await questions.load();
    const gw = await startGateway({
      port: 0,
      feed: new Feed(),
      inbox: await testInbox(),
      tasks,
      questions,
      handlers: {
        chat: async () => ({ reply: "", runId: "r" }),
        enqueueWake: async () => ({ id: "w" }),
        status: () => {
          throw new Error("status-boom");
        },
        contextList: () => ({}),
        contextDelete: () => ({ deleted: false }),
        contextInject: () => ({ injected: false }),
        skillsList: () => ({}),
        skillsRefresh: async () => ({}),
        skillContent: () => ({ content: "" }),
        toggleSkill: () => ({ ok: false }),
        mcpList: () => ({}),
        toggleTool: () => ({ ok: false }),
        mcpServerUpsert: async () => ({ ok: false }),
        mcpServerDelete: async () => ({ ok: false }),
        providerGet: () => ({}),
        providerSet: () => ({ ok: false }),
        providerTest: async () => ({ ok: false }),
        modelConfigGet: () => ({}),
        modelConfigSet: () => ({ ok: false }),
        openDir: () => ({ ok: false }),
        promptGet: () => ({}),
        promptSave: () => ({ saved: false, bytes: 0 }),
        runEvents: () => [],
        deleteWakes: async () => 0,
        queryRuns: () => [],
        select: () => ({ columns: [], rows: [] }),
        scheduleGet: () => ({ builtin: {}, custom: [] }),
        builtinSet: (patch) => ({ written: false, builtin: { ...patch } }),
        customAdd: () => ({ id: "" }),
        customUpdate: () => undefined,
        customDelete: () => undefined,
        usageDaily: () => ({ days: [], today: { day: "", usedCny: 0, requests: 0 }, budget: { dailyCny: 2 }, pricing: {} }),
        dreamRun: () => ({ ok: true }),
        dreamStatus: () => ({ enabled: false }),
        dreamReport: () => ({ ok: false, error: "报告不存在或不可读" }),
      },
    });
    gateways.push(gw);
    const resp = await fetch(`http://127.0.0.1:${gw.port}/status?token=${gw.token}`);
    expect(resp.status).toBe(400);
    expect(((await resp.json()) as { error: string }).error).toContain("status-boom");
  });
});

// ---- 批3（T-128）：优雅关停不再等 SSE 长连接。close 实现=先 server.close()（停
// 接入）再立即 server.closeAllConnections()（node≥18.2，typeof 特性检测）——
// 否则开着 /events 页面时 SIGINT/SIGTERM 的 gateway.close().finally(exit)
// 永不落定。本用例起真实回环 server → 建 SSE 连接 → close → 断言限时 resolve
// 且客户端连接被断开。----
describe("gateway 批3：close 断开 SSE 长连接", () => {
  it("SSE 连接在册时 close 在限时内 resolve，且客户端连接被断开", async () => {
    const gw = await start(new Feed(), await testInbox());
    gateways.splice(gateways.indexOf(gw), 1); // 本用例自行 close，afterEach 不重复收口
    const resp = await fetch(`http://127.0.0.1:${gw.port}/events?token=${gw.token}`);
    expect(resp.headers.get("content-type")).toContain("text/event-stream");
    const reader = resp.body!.getReader();
    const decoder = new TextDecoder();
    // 读完 retry 行确认 SSE 通道已建立（服务端长连接在册）
    const first = await reader.read();
    expect(decoder.decode(first.value)).toContain("retry");

    // close 必须落定（旧实现：SSE 挂着，close 回调永不触发 → 永不 resolve）
    const closeOutcome = await Promise.race([
      gw.close().then(() => "resolved" as const),
      new Promise((r) => setTimeout(() => r("timeout"), 2000)),
    ]);
    expect(closeOutcome).toBe("resolved");

    // SSE 客户端连接被服务端断开：EOF（FIN）或读错误（RST）皆算断开
    const end = await Promise.race([
      reader.read().then((r) => (r.done ? "eof" : "data")).catch(() => "reset"),
      new Promise((r) => setTimeout(() => r("timeout"), 2000)),
    ]);
    expect(end === "eof" || end === "reset").toBe(true);
  });
});

// ---- 运行 #5 批 C 追加（只追加不改既有）：R5-11 safeName 尾点/尾空格/
// 控制符边角矩阵 + R5-12 读体超限仍回结构化 400（旧口径 destroy() 客户端
// 只见 ECONNRESET）。文件纪律沿用：本文件 diff 只允许末尾追加。----
describe("gateway 批C：safeName 边角加固 + 超限体 400", () => {
  it("safeName 边角矩阵：尾点/尾空格/控制符/纯空白拒；前导点与内部空格照旧放行", async () => {
    const { safeName } = await import("../src/gateway/server.ts");
    // R5-11 新增拒绝面③：控制符（\u0000-\u001f）
    expect(safeName("a\t")).toBeNull();
    expect(safeName("a\nb")).toBeNull();
    // 新增拒绝面④：尾点/尾空格——Win32 落盘剥除，登记名≠实得名
    expect(safeName("a.")).toBeNull();
    expect(safeName("a .")).toBeNull();
    expect(safeName("a. ")).toBeNull();
    expect(safeName("a ")).toBeNull();
    // 新增拒绝面⑤：纯空白（trim 后为空）
    expect(safeName(" ")).toBeNull();
    // 边界不误伤：前导点、内部空格、多段点照旧放行（既有放行行为）
    expect(safeName(".a")).toBe(".a");
    expect(safeName("a.txt")).toBe("a.txt");
    expect(safeName("照片 1.png")).toBe("照片 1.png");
    expect(safeName("a.b.c")).toBe("a.b.c");
  });

  it("读体超限 → 结构化 400 JSON 而非连接重置（R5-12）；正常体同路由不受影响", async () => {
    const gw = await start(new Feed(), await testInbox());
    // /schedule/builtin bodyLimit=4096：超限体（>4096 字节）应得 400 + JSON error
    const res = await fetch(`http://127.0.0.1:${gw.port}/schedule/builtin`, {
      method: "POST",
      headers: { authorization: `Bearer ${gw.token}`, "content-type": "application/json" },
      body: JSON.stringify({ digestCron: "x".repeat(5000) }),
    });
    expect(res.status).toBe(400);
    expect(((await res.json()) as { error: string }).error).toContain("body too large");
    // 同路由正常体照旧 200（超限分支不影响常规请求）
    const ok = await post(gw, "/schedule/builtin", { digestCron: "0 * * * *" }, gw.token);
    expect(ok.status).toBe(200);
    expect(((await ok.json()) as { written: boolean }).written).toBe(true);
  });

  it("GET /usage/daily（批 3）：handler 回显 + days 钳位（1~30）+ 无 token 401", async () => {
    let askedDays: number | null = null;
    const gw = await start(new Feed(), await testInbox(), {
      usageDaily: (days) => {
        askedDays = days;
        return {
          days: [{ day: "2026-12-06", requests: 3, promptTokens: 3000,
                   completionTokens: 300, cacheHitTokens: 2400, estCny: 0.12,
                   byKind: { "run-auto": { requests: 3, estCny: 0.12 } } }],
          today: { day: "2026-12-06", usedCny: 0.12, requests: 3 },
          budget: { dailyCny: 2 },
          pricing: { inputMiss: 1, inputHit: 0.02, output: 4, peakMultiplier: 2 },
        };
      },
    });
    const unauth = await fetch(`http://127.0.0.1:${gw.port}/usage/daily`);
    expect(unauth.status).toBe(401);
    const resp = await fetch(`http://127.0.0.1:${gw.port}/usage/daily?days=99&token=${gw.token}`);
    expect(resp.status).toBe(200);
    expect(askedDays).toBe(30); // 99 → 钳到 30
    const body = (await resp.json()) as { days: unknown[]; today: { usedCny: number }; budget: { dailyCny: number } };
    expect(body.days).toHaveLength(1);
    expect(body.today.usedCny).toBeCloseTo(0.12, 6);
    expect(body.budget.dailyCny).toBe(2);
    const small = await fetch(`http://127.0.0.1:${gw.port}/usage/daily?days=0&token=${gw.token}`);
    expect(small.status).toBe(200); // 0 → 缺省 7（Number("0")||7 的口径，0 视为未传）
    expect(askedDays).toBe(7);
  });
});

// ---- 运行 #5 批 D 追加（R5-T01 余量，只追加不改既有）：/run-events 路由
// 挂真 RunDb——层与批 A db.test.ts 互补（彼为 toTimelineEvents 函数单元，
// 此为 HTTP 路由集成：临时目录真建库 → 真查询 → main.ts 同款接线读回）。
// 事件铺装含一条超长 data（>4000 字符仍合法 JSON，R5-09 后 DB 层原样入库）
// 与一条手工坏 JSON 行（历史字符串切片残留形态）。文件纪律：本文件 diff
// 只允许末尾追加，RunDb/toTimelineEvents 经动态 import 引入。----
describe("gateway /run-events 挂真 RunDb（路由集成）", () => {
  type Handlers = Parameters<typeof startGateway>[0]["handlers"];

  /** 与既有 stub 同构的管理面空壳（仅 runEvents 挂真实现） */
  function stubHandlers(runEvents: Handlers["runEvents"]): Handlers {
    return {
      chat: async () => ({ reply: "", runId: "r" }),
      enqueueWake: async () => ({ id: "w" }),
      status: () => ({}),
      contextList: () => ({}),
      contextDelete: () => ({ deleted: false }),
      contextInject: () => ({ injected: false }),
      skillsList: () => ({}),
      skillsRefresh: async () => ({}),
      skillContent: () => ({ content: "" }),
      toggleSkill: () => ({ ok: false }),
      mcpList: () => ({}),
      toggleTool: () => ({ ok: false }),
      mcpServerUpsert: async () => ({ ok: false }),
      mcpServerDelete: async () => ({ ok: false }),
      providerGet: () => ({}),
      providerSet: () => ({ ok: false }),
      providerTest: async () => ({ ok: false }),
      modelConfigGet: () => ({}),
      modelConfigSet: () => ({ ok: false }),
      openDir: () => ({ ok: false }),
      promptGet: () => ({}),
      promptSave: () => ({ saved: false, bytes: 0 }),
      deleteWakes: async () => 0,
      queryRuns: () => [],
      select: () => ({ columns: [], rows: [] }),
      scheduleGet: () => ({ builtin: {}, custom: [] }),
      builtinSet: (patch: Record<string, string>) => ({ written: true, builtin: { ...patch } }),
      customAdd: (name: string, cron: string, prompt: string) => ({ id: "x", name, cron, prompt }),
      customUpdate: () => undefined,
      customDelete: () => undefined,
      usageDaily: () => ({ days: [], today: { day: "", usedCny: 0, requests: 0 }, budget: { dailyCny: 2 }, pricing: {} }),
      dreamRun: () => ({ ok: true }),
      dreamStatus: () => ({ enabled: false }),
      dreamReport: () => ({ ok: false, error: "报告不存在或不可读" }),
      runEvents,
    };
  }

  async function startRealRunEvents(): Promise<{
    gw: Gateway;
    db: import("../src/db/db.ts").RunDb;
  }> {
    const { RunDb, toTimelineEvents } = await import("../src/db/db.ts");
    const dir = await mkdtemp(path.join(tmpdir(), "gah-runev-"));
    const db = new RunDb(path.join(dir, "gah.db"));
    const gw = await startGateway({
      port: 0,
      feed: new Feed(),
      inbox: await testInbox(),
      tasks: new TaskStore(path.join(dir, "tasks.json")),
      questions: new QuestionStore(path.join(dir, "questions.json")),
      handlers: stubHandlers((runId) => {
        // main.ts 装配同款接线：单条目读取上限 500（最新），坏行容错读回
        const rows = db.queryEvents(runId);
        const recent = rows.length > 500 ? rows.slice(-500) : rows;
        return toTimelineEvents(recent);
      }),
    });
    gateways.push(gw);
    return { gw, db };
  }

  it("真库读回：超长事件（>4000）数据可解析、坏 JSON 行标 [损坏] 不牵连、无 runId 400", async () => {
    const { gw, db } = await startRealRunEvents();
    db.appendEvent({ runId: "wf-1", tsMs: 1, type: "run-started", data: JSON.stringify({ note: 1 }) });
    const longBlob = "x".repeat(4500); // > EVENT_DATA_CAP(4000)，仍是合法 JSON
    db.appendEvent({ runId: "wf-1", tsMs: 2, type: "assistant-message", data: JSON.stringify({ blob: longBlob }) });
    db.appendEvent({ runId: "wf-1", tsMs: 3, type: "tool-call", data: '{"a":1' }); // 手工坏 JSON 行

    const resp = await fetch(`http://127.0.0.1:${gw.port}/run-events?runId=wf-1&token=${gw.token}`);
    expect(resp.status).toBe(200);
    const body = (await resp.json()) as {
      runId: string;
      events: Array<{ tsMs: number; type: string; data?: unknown }>;
    };
    expect(body.runId).toBe("wf-1");
    expect(body.events).toHaveLength(3);
    expect(body.events[0]).toEqual({ tsMs: 1, type: "run-started", data: { note: 1 } });
    // 超长事件读回 data 为已解析对象（路由层响应整体可 JSON 化，不再整 run 400）
    expect(body.events[1].type).toBe("assistant-message");
    expect(typeof body.events[1].data).toBe("object");
    expect((body.events[1].data as { blob: string }).blob).toHaveLength(4500);
    // 坏行：该条 type 加 [损坏] 后缀、data 缺省，不牵连其余条目
    expect(body.events[2].type).toBe("tool-call[损坏]");
    expect(body.events[2].data).toBeUndefined();

    // 路由参数校验：无 runId → 400
    const noId = await fetch(`http://127.0.0.1:${gw.port}/run-events?token=${gw.token}`);
    expect(noId.status).toBe(400);
  });
});

// ---- 网页改造批追加：GET /ui/theme（桌面端写 GAH_HOME/ui-theme.json，网页
// 启动拉取）。GAH_HOME 环境变量按请求现读，测试内换临时目录、finally 还原。----
describe("gateway 网页主题：GET /ui/theme", () => {
  it("读 GAH_HOME/ui-theme.json 回显；缺失/坏档回深色默认；鉴权同页面其他 fetch（无 token 401）", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-theme-"));
    const prevHome = process.env.GAH_HOME;
    process.env.GAH_HOME = dir;
    try {
      const gw = await start(new Feed(), await testInbox());
      // 鉴权口径：非豁免端点，无 token 401
      const noAuth = await fetch(`http://127.0.0.1:${gw.port}/ui/theme`);
      expect(noAuth.status).toBe(401);
      // 文件缺失 → 深色默认（现网默认色；T-147 中性字段落空串）
      const missing = await fetch(`http://127.0.0.1:${gw.port}/ui/theme?token=${gw.token}`);
      expect(missing.status).toBe(200);
      expect(await missing.json()).toEqual({
        mode: "dark", accent: "#5b93ff", accentHover: "#79a6ff",
        accentSoft: "rgba(91,147,255,.18)", accentStrong: "#416fdc",
        accentStrongHover: "#3d6ce0", onAccent: "#ffffff",
        bg: "", panel: "", panelHover: "", subtle: "", line: "", divider: "",
        fg: "", dim: "", dim2: "", hover: "", ctrl: "", ctrlBorder: "",
        err: "", ok: "",
      });
      // 好档 → 回显（每请求现读，设置变更热跟随）；未知字段不外透
      await writeFile(
        path.join(dir, "ui-theme.json"),
        JSON.stringify({
          mode: "light", accent: "#D9B45C", accentHover: "#E4C47C",
          accentSoft: "rgba(217,180,92,0.18)", onAccent: "#1C1A17",
          accentStrong: "#B08D3E", accentStrongHover: "#E4C47C", extra: "drop",
          bg: "#F2EEE6", panel: "#FBF9F4", fg: "#26221B",
        }),
      );
      const themed = await fetch(`http://127.0.0.1:${gw.port}/ui/theme?token=${gw.token}`);
      expect(await themed.json()).toEqual({
        mode: "light", accent: "#D9B45C", accentHover: "#E4C47C",
        accentSoft: "rgba(217,180,92,0.18)", accentStrong: "#B08D3E",
        accentStrongHover: "#E4C47C", onAccent: "#1C1A17",
        bg: "#F2EEE6", panel: "#FBF9F4", panelHover: "", subtle: "",
        line: "", divider: "", fg: "#26221B", dim: "", dim2: "",
        hover: "", ctrl: "", ctrlBorder: "", err: "", ok: "",
      });
      // 坏档（非 JSON）→ 深色默认
      await writeFile(path.join(dir, "ui-theme.json"), "{oops");
      const bad = await fetch(`http://127.0.0.1:${gw.port}/ui/theme?token=${gw.token}`);
      expect(((await bad.json()) as { mode: string }).mode).toBe("dark");
    } finally {
      if (prevHome === undefined) delete process.env.GAH_HOME;
      else process.env.GAH_HOME = prevHome;
    }
  });
});

// ---- 内置域 CLI 门禁（网页「内部工具」管理面）：GET /cli/tools + POST /cli/toggle。
// 假 CLI：GOODYBOX_CLI 指向 node.exe，execFile 以 GAH_HOME 为 cwd 跑 ["tools"]，
// 临时目录落 tools.js 即成「node -e 包装脚本」等效的假 CLI（真实 spawn 全链路，
// 无需真 exe）。toggle 不触达 CLI，走临时 GAH_HOME 验证 disabled 数组读写往返。----
describe("gateway 内置域 CLI 门禁：/cli/tools 与 /cli/toggle", () => {
  it("/cli/tools：未设 GOODYBOX_CLI 503；假 CLI 输出 JSON 数组原样透传；非零退出/坏 JSON 503；鉴权同相邻端点", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-clitools-"));
    const prevHome = process.env.GAH_HOME;
    const prevCli = process.env.GOODYBOX_CLI;
    process.env.GAH_HOME = dir;
    delete process.env.GOODYBOX_CLI;
    try {
      const gw = await start(new Feed(), await testInbox());
      // 鉴权：非豁免端点（auth 口径跟随相邻端点），无 token 401
      const noAuth = await fetch(`http://127.0.0.1:${gw.port}/cli/tools`);
      expect(noAuth.status).toBe(401);
      // GOODYBOX_CLI 未设 → 503 {error}
      const unset = await fetch(`http://127.0.0.1:${gw.port}/cli/tools?token=${gw.token}`);
      expect(unset.status).toBe(503);
      expect(((await unset.json()) as { error: string }).error).toContain("GOODYBOX_CLI");
      // 假 CLI（node tools.js）：固定 JSON 数组，全名字段原样透传不加工
      process.env.GOODYBOX_CLI = process.execPath;
      await writeFile(
        path.join(dir, "tools.js"),
        'console.log(JSON.stringify([' +
          '{name:"goodybox_todo_add",description:"记一条代办",module:"todo",inputSchema:{type:"object"},enabled:true},' +
          '{name:"goodybox_calendar_query",description:"查日程",module:"calendar",inputSchema:{type:"string"},enabled:false},' +
        ']));\n',
      );
      const ok = await fetch(`http://127.0.0.1:${gw.port}/cli/tools?token=${gw.token}`);
      expect(ok.status).toBe(200);
      expect(await ok.json()).toEqual([
        { name: "goodybox_todo_add", description: "记一条代办", module: "todo", inputSchema: { type: "object" }, enabled: true },
        { name: "goodybox_calendar_query", description: "查日程", module: "calendar", inputSchema: { type: "string" }, enabled: false },
      ]);
      // 假 CLI 非零退出 → 503
      await writeFile(path.join(dir, "tools.js"), "process.exit(3);\n");
      const fail = await fetch(`http://127.0.0.1:${gw.port}/cli/tools?token=${gw.token}`);
      expect(fail.status).toBe(503);
      expect(((await fail.json()) as { error: string }).error).toContain("失败");
      // 假 CLI 输出坏 JSON → 503
      await writeFile(path.join(dir, "tools.js"), 'console.log("{oops");\n');
      const bad = await fetch(`http://127.0.0.1:${gw.port}/cli/tools?token=${gw.token}`);
      expect(bad.status).toBe(503);
    } finally {
      if (prevHome === undefined) delete process.env.GAH_HOME;
      else process.env.GAH_HOME = prevHome;
      if (prevCli === undefined) delete process.env.GOODYBOX_CLI;
      else process.env.GOODYBOX_CLI = prevCli;
    }
  });

  it("/cli/toggle：全名/短名归一写 disabled 数组往返；目录缺失自建；坏档自愈；缺参/空短名 400；无 token 401", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-clitoggle-"));
    const prevHome = process.env.GAH_HOME;
    process.env.GAH_HOME = dir;
    try {
      const gw = await start(new Feed(), await testInbox());
      const file = path.join(dir, "ui-cli-tools.json");
      // 鉴权：非豁免端点，无 token 401
      const noAuth = await fetch(`http://127.0.0.1:${gw.port}/cli/toggle`, {
        method: "POST",
        headers: { "content-type": "application/json" },
        body: JSON.stringify({ name: "x", enabled: false }),
      });
      expect(noAuth.status).toBe(401);
      // 全名停用 → 归一为短名入数组；GAH 目录缺失自建
      const off = await post(gw, "/cli/toggle", { name: "goodybox_todo_delete", enabled: false }, gw.token);
      expect(off.status).toBe(200);
      expect(await off.json()).toEqual({ ok: true, name: "todo_delete", enabled: false });
      expect(JSON.parse(await readFile(file, "utf8"))).toEqual({ disabled: ["todo_delete"] });
      // 短名再停一件（同一请求口径两种名字形态都能收）
      await post(gw, "/cli/toggle", { name: "todo_add", enabled: false }, gw.token);
      expect(JSON.parse(await readFile(file, "utf8"))).toEqual({ disabled: ["todo_delete", "todo_add"] });
      // 重复停用幂等：不重复入数组
      await post(gw, "/cli/toggle", { name: "todo_delete", enabled: false }, gw.token);
      expect(JSON.parse(await readFile(file, "utf8"))).toEqual({ disabled: ["todo_delete", "todo_add"] });
      // 全名启用 → 移出数组，另一件保留
      const on = await post(gw, "/cli/toggle", { name: "goodybox_todo_delete", enabled: true }, gw.token);
      expect(on.status).toBe(200);
      expect(await on.json()).toEqual({ ok: true, name: "todo_delete", enabled: true });
      expect(JSON.parse(await readFile(file, "utf8"))).toEqual({ disabled: ["todo_add"] });
      // 坏档 → 视为全启用，写回即自愈成合法 JSON
      await writeFile(file, "{oops");
      await post(gw, "/cli/toggle", { name: "calendar_add", enabled: false }, gw.token);
      expect(JSON.parse(await readFile(file, "utf8"))).toEqual({ disabled: ["calendar_add"] });
      // 缺参/坏参 → 400（形态同 /mcp/toggle）；goodybox_ 前缀归一后为空亦拒
      expect((await post(gw, "/cli/toggle", { name: "x" }, gw.token)).status).toBe(400);
      expect((await post(gw, "/cli/toggle", { enabled: false }, gw.token)).status).toBe(400);
      expect((await post(gw, "/cli/toggle", { name: "goodybox_", enabled: false }, gw.token)).status).toBe(400);
    } finally {
      if (prevHome === undefined) delete process.env.GAH_HOME;
      else process.env.GAH_HOME = prevHome;
    }
  });
});
