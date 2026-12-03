// session 用例：JSONL 冷恢复/坏行容忍；收件箱折叠/状态机/崩溃回退 pending
import { appendFile, mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { WakeInbox } from "../src/session/inbox.ts";
import { JsonlSession } from "../src/session/store.ts";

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
});
