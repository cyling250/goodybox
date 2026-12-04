// gateway 用例：单 token 鉴权、wake 入箱、feed 回放、SSE 推流；M2 三原语端点
//（chat 流式/task 创建与确认/question 回注）
import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { Feed } from "../src/feed/feed.ts";
import { startGateway, type Gateway } from "../src/gateway/server.ts";
import { ObsLog } from "../src/obs/obs.ts";
import { QuestionStore } from "../src/questions/questions.ts";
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
      mcpList: () => ({ modules: [], servers: [], builtinTools: ["fs"] }),
      toggleTool: (name, enabled) => ({ ok: name === "goodybox_system_info" && enabled }),
      mcpModuleSet: async (id, enabled) => ({ ok: id === "calendar" && enabled }),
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
    expect(inbox.takeNextPending()?.text).toBe("看看日历");
    expect(inbox.takeNextPending()?.source).toBe("manual");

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
    const mcp = (await get("/mcp?")) as { modules: unknown[]; servers: unknown[] };
    expect(Array.isArray(mcp.modules)).toBe(true);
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
