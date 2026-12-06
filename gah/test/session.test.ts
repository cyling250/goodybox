// session 用例：JSONL 冷恢复/坏行容忍；收件箱折叠/状态机/崩溃回退 pending；
// 并发追加落盘序=调用序（数据完整性批2）
import { appendFile, mkdtemp, readFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { WakeInbox, isStateless } from "../src/session/inbox.ts";
import { AppendLog, JsonlSession } from "../src/session/store.ts";

async function tmpFile(name: string): Promise<string> {
  const dir = await mkdtemp(path.join(tmpdir(), "gah-session-"));
  return path.join(dir, name);
}

describe("JsonlSession", () => {
  it("追加后冷恢复：message 折叠、meta 不混入消息流", async () => {
    const file = await tmpFile("session.jsonl");
    const a = new JsonlSession(file);
    await a.appendMessage({ role: "user", content: "第一句" });
    await a.appendMessage({ role: "assistant", content: "第一答" });
    await a.appendMeta({ event: "run-finished", runId: "r1" });
    await a.appendMessage({ role: "user", content: "第二句" });

    const b = new JsonlSession(file);
    await b.load();
    expect(b.messages()).toHaveLength(3);
    expect(b.messages()[1].content).toBe("第一答");
    expect(b.skippedLines).toBe(0);
  });

  it("崩溃撕裂尾行跳过不炸", async () => {
    const file = await tmpFile("session.jsonl");
    const a = new JsonlSession(file);
    await a.appendMessage({ role: "user", content: "完整的" });
    await appendFile(file, '{"type":"message","tsMs":1,"message":{"role":"assistant","con'); // 半行

    const b = new JsonlSession(file);
    await b.load();
    expect(b.messages()).toHaveLength(1);
    expect(b.skippedLines).toBe(1);
  });

  it("压缩点折叠：appendCompacted 重置消息流，冷恢复同口径", async () => {
    const file = await tmpFile("session.jsonl");
    const a = new JsonlSession(file);
    await a.appendMessage({ role: "user", content: "老消息1" });
    await a.appendMessage({ role: "assistant", content: "老消息2" });
    const baseline = [
      { role: "system" as const, content: "系统提示词" },
      { role: "user" as const, content: "[上下文压缩点]\n摘要" },
      { role: "assistant" as const, content: "近期保留" },
    ];
    await a.appendCompacted(baseline);
    await a.appendMessage({ role: "user", content: "压缩后新消息" });

    const b = new JsonlSession(file);
    await b.load();
    expect(b.messages()).toHaveLength(4);
    expect(b.messages()[0].role).toBe("system");
    expect(b.messages()[1].content).toContain("上下文压缩点");
    expect(b.messages()[3].content).toBe("压缩后新消息"); // 折叠后可继续追加
  });

  it("百次并发追加：落盘序=调用序，冷恢复不丢行不错序（锁行为防回退）", async () => {
    const file = await tmpFile("session-race.jsonl");
    const a = new JsonlSession(file);
    await Promise.all(
      Array.from({ length: 100 }, (_, i) => a.appendMessage({ role: "user", content: `消息 ${i}` })),
    );

    const raw = await readFile(file, "utf8");
    const lines = raw.trim().split("\n");
    expect(lines).toHaveLength(100);
    // 行序即调用序：第 i 行必是第 i 次调用的内容
    expect(JSON.parse(lines[0])).toMatchObject({ message: { content: "消息 0" } });
    expect(JSON.parse(lines[99])).toMatchObject({ message: { content: "消息 99" } });

    const b = new JsonlSession(file);
    await b.load();
    expect(b.messages()).toHaveLength(100);
    expect(b.messages()[99].content).toBe("消息 99");
    expect(b.skippedLines).toBe(0);
  });
});

describe("WakeInbox", () => {
  it("入队→折叠恢复：顺序与状态保持", async () => {
    const file = await tmpFile("wake.jsonl");
    const a = new WakeInbox(file);
    const i1 = await a.enqueue("manual", "第一件事");
    await a.enqueue("calendar", "第二件事");
    await a.setStatus(i1.id, { status: "running", startedAtMs: 1 });
    await a.setStatus(i1.id, { status: "done", finishedAtMs: 2 });

    const b = new WakeInbox(file);
    await b.load();
    expect(b.all()).toHaveLength(2);
    expect(b.all()[0].id).toBe(i1.id);
    expect(b.all()[0].status).toBe("done");
    expect(b.all()[1].text).toBe("第二件事");
    expect(b.pendingCount()).toBe(1);
    expect(b.takeNextPending()?.text).toBe("第二件事");
  });

  it("崩溃遗留 running → 冷恢复回退 pending 并落盘", async () => {
    const file = await tmpFile("wake.jsonl");
    const a = new WakeInbox(file);
    const item = await a.enqueue("gateway", "断电时正在跑");
    await a.setStatus(item.id, { status: "running", startedAtMs: 1 });

    const b = new WakeInbox(file);
    await b.load();
    expect(b.all()[0].status).toBe("pending");
    expect(b.pendingCount()).toBe(1);
    // 回退也落盘：第三个实例读到的仍是 pending
    const c = new WakeInbox(file);
    await c.load();
    expect(c.all()[0].status).toBe("pending");
  });

  it("tombstone 删除：折叠消失、文件留审计、重复删不计", async () => {
    const file = await tmpFile("wake.jsonl");
    const a = new WakeInbox(file);
    const x = await a.enqueue("manual", "会被删的");
    const y = await a.enqueue("manual", "留下来的");
    expect(await a.deleteIds([x.id, x.id, "不存在"])).toBe(1); // 重复删不计
    expect(a.pendingCount()).toBe(1);

    const b = new WakeInbox(file);
    await b.load();
    expect(b.all().find((i) => i.id === x.id)?.deleted).toBe(true); // 文件审计保留
    expect(b.pendingCount()).toBe(1); // 折叠视图已排除
    expect(await b.deleteIds([x.id])).toBe(0); // 已删不重复计数
  });

  it("onEnqueued 回调在 enqueue 时触发", async () => {
    const file = await tmpFile("wake.jsonl");
    const inbox = new WakeInbox(file);
    let kicked = 0;
    inbox.onEnqueued = () => kicked++;
    await inbox.enqueue("manual", "x");
    expect(kicked).toBe(1);
  });

  it("百次并发 enqueue+setStatus 交错：落盘序=调用序，折叠终态=最后一次调用", async () => {
    const file = await tmpFile("wake-race.jsonl");
    const inbox = new WakeInbox(file);
    const item = await inbox.enqueue("manual", "并发写");
    // 同一条目交错双态写百次：第 k 次（1 基）奇数→pending、偶数→done，
    // 末次（#100）应为 done；若落盘乱序（线程池竞争），last-wins 折叠
    // 可能读到旧状态（重启后 done 回退 pending 被重复执行的根因）
    await Promise.all(
      Array.from({ length: 100 }, (_, i) =>
        inbox.setStatus(item.id, { status: i % 2 === 0 ? "pending" : "done" }),
      ),
    );

    const raw = await readFile(file, "utf8");
    const lines = raw.trim().split("\n");
    expect(lines).toHaveLength(101); // 1 入队 + 100 次状态写，一行不丢
    const statuses = lines
      .slice(1)
      .map((l) => (JSON.parse(l) as { status: string }).status);
    expect(statuses).toEqual(
      Array.from({ length: 100 }, (_, i) => (i % 2 === 0 ? "pending" : "done")),
    );

    const reloaded = new WakeInbox(file);
    await reloaded.load();
    expect(reloaded.all()).toHaveLength(1);
    expect(reloaded.all()[0].status).toBe("done"); // 最后一次调用的状态
  });

  // ---- T-127 批 1-2：无历史判定与入箱标记 ----

  it("isStateless 四格矩阵：schedule 无延迟=是 / schedule 有延迟=否 / 显式字段优先 / manual=否", () => {
    // schedule 即时入箱（三件套/用户 CRON）→ 无历史
    expect(isStateless({ source: "schedule", deliverAtMs: undefined })).toBe(true);
    // schedule_wake 延迟 follow-up → 回主时间线
    expect(isStateless({ source: "schedule", deliverAtMs: Date.now() + 60_000 })).toBe(false);
    // 显式字段有值取字段（无历史 run 排定的延迟唤醒继续无历史）
    expect(
      isStateless({ source: "schedule", deliverAtMs: Date.now() + 60_000, stateless: true }),
    ).toBe(true);
    expect(isStateless({ source: "schedule", deliverAtMs: undefined, stateless: false })).toBe(false);
    // 手动/回注/任务/网关默认有历史
    expect(isStateless({ source: "manual", deliverAtMs: undefined })).toBe(false);
    expect(isStateless({ source: "task:x", deliverAtMs: undefined })).toBe(false);
  });

  it("enqueue 第 5 参带 stateless：折叠落盘可读回", async () => {
    const file = await tmpFile("wake-stateless.jsonl");
    const inbox = new WakeInbox(file);
    await inbox.enqueue("schedule", "继承无历史", Date.now() + 60_000, undefined, true);
    const b = new WakeInbox(file);
    await b.load();
    expect(b.all()[0].stateless).toBe(true);
  });

  it("取即认领（批 1-1，P-119 回归）：takeNextPending 同步置 running 落快照，第二取拿不到同条目", async () => {
    const file = await tmpFile("wake-claim.jsonl");
    const inbox = new WakeInbox(file);
    const a = await inbox.enqueue("schedule", "甲");
    const b = await inbox.enqueue("schedule", "乙");

    const taken = inbox.takeNextPending();
    expect(taken?.id).toBe(a.id);
    expect(taken?.status).toBe("running"); // 认领即置位
    expect(typeof taken?.startedAtMs).toBe("number");
    expect(inbox.takeNextPending()?.id).toBe(b.id); // 窗口期不再重复取到甲
    expect(inbox.takeNextPending()).toBeUndefined();

    // 认领已落盘：原始文件里有甲的 running 快照行（新实例 load 会按崩溃
    // 恢复口径回退 pending 补跑——那是既定语义，此处验证的是落盘本身）
    const raw = await readFile(file, "utf8");
    const snapshots = raw
      .trim()
      .split("\n")
      .map((l) => JSON.parse(l) as { id: string; status: string });
    expect(snapshots.some((s) => s.id === a.id && s.status === "running")).toBe(true);
    expect(snapshots.some((s) => s.id === b.id && s.status === "running")).toBe(true);
  });
});

describe("AppendLog（批 1-2：无历史 run 转录流水）", () => {
  it("按日分文件追加，message/meta 行序=调用序", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-autolog-"));
    const log = new AppendLog(dir);
    await log.appendMeta({ event: "run-failed", runId: "r1" });
    await log.appendMessage({ role: "user", content: "任务正文" });

    const files = (await import("node:fs/promises")).readdir;
    const names = (await files(dir)).filter((f) => f.endsWith(".jsonl"));
    expect(names).toHaveLength(1);
    expect(names[0]).toMatch(/^\d{4}-\d{2}-\d{2}\.jsonl$/);
    const raw = await readFile(path.join(dir, names[0]), "utf8");
    const lines = raw.trim().split("\n");
    expect(lines).toHaveLength(2);
    expect(JSON.parse(lines[0])).toMatchObject({ meta: { runId: "r1" } });
    expect(JSON.parse(lines[1])).toMatchObject({ message: { content: "任务正文" } });
  });

  it("构造时清 30 天前的旧档（mtime 判据），新档不动", async () => {
    const { writeFile, utimes } = await import("node:fs/promises");
    const dir = await mkdtemp(path.join(tmpdir(), "gah-autolog2-"));
    const oldFile = path.join(dir, "2026-01-01.jsonl");
    const newFile = path.join(dir, "keep.jsonl");
    await writeFile(oldFile, "{}\n", "utf8");
    await writeFile(newFile, "{}\n", "utf8");
    const stale = new Date(Date.now() - 40 * 24 * 3600_000);
    await utimes(oldFile, stale, stale);

    new AppendLog(dir); // 构造即清理
    const names = (await (await import("node:fs/promises")).readdir(dir)).sort();
    expect(names).toEqual(["keep.jsonl"]);
  });
});
