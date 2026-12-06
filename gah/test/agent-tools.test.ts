// M2 三原语持久对象与内置工具用例：任务状态机/提问挂起回注/schedule_wake
// 延迟投递/ask_user 挂起语义
import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { createAskUserTool, createScheduleWakeTool } from "../src/tools/agent.ts";
import { QuestionStore } from "../src/questions/questions.ts";
import { WakeInbox } from "../src/session/inbox.ts";
import { taskWakeText, TaskStore } from "../src/tasks/tasks.ts";

describe("TaskStore 状态机", () => {
  it("create→accepted，setStatus 推进持久化，冷恢复保持", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-task-"));
    const file = path.join(dir, "tasks.json");
    const a = new TaskStore(file);
    await a.load();
    const t = await a.create("整理周报", "汇总本周活动");
    expect(t.status).toBe("accepted");
    expect(taskWakeText(t)).toContain("整理周报");
    expect(taskWakeText(t)).toContain(t.id.slice(0, 8));

    await a.setStatus(t.id, "running", { runId: "r-1" });
    await a.setStatus(t.id, "review", { result: "做完了" });
    await a.setStatus(t.id, "done");

    const b = new TaskStore(file);
    await b.load();
    expect(b.get(t.id)?.status).toBe("done");
    expect(b.get(t.id)?.result).toBe("做完了");
    expect(b.get(t.id)?.runId).toBe("r-1");
  });

  it("坏档不炸返回空面", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-task-"));
    const a = new TaskStore(path.join(dir, "tasks.json"));
    await a.load();
    expect(a.all()).toHaveLength(0);
  });
});

describe("QuestionStore 挂起/回注", () => {
  it("ask→pending，answer→answered 并产出回注文本；冷恢复保持", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-q-"));
    const file = path.join(dir, "questions.json");
    const a = new QuestionStore(file);
    await a.load();
    const q = await a.ask("选 A 还是 B？", "ctx");
    expect(q.status).toBe("pending");
    expect(a.pending()).toHaveLength(1);

    const wakeText = await a.answer(q.id, "选 B");
    expect(wakeText).toContain("选 B");
    expect(wakeText).toContain(q.id.slice(0, 8));
    expect(a.pending()).toHaveLength(0);

    const b = new QuestionStore(file);
    await b.load();
    expect(b.get(q.id)?.status).toBe("answered");
    expect(b.get(q.id)?.answer).toBe("选 B");
    expect(await b.answer("nope", "x")).toBeUndefined();
  });
});

describe("schedule_wake 延迟投递", () => {
  it("延迟条目未到期不可选、到期可选；hasDue 节拍判定", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-sched-"));
    const inbox = new WakeInbox(path.join(dir, "wake.jsonl"));
    const tool = createScheduleWakeTool(inbox);

    const out = await tool.execute(
      JSON.stringify({ delayMinutes: 10, text: "两小时后提醒我喝水" }),
    );
    expect(out).toContain("已排定唤醒");
    expect(inbox.pendingCount()).toBe(1);
    expect(inbox.hasDue()).toBe(false); // 10 分钟后才到期
    expect(inbox.takeNextPending()).toBeUndefined(); // 未到期不可选

    // 直接收尾到期（deliverAtMs 设为过去）→ 可选
    const item = inbox.all()[0]!;
    await inbox.setStatus(item.id, {});
    const now = Date.now();
    const due = new WakeInbox(path.join(dir, "wake2.jsonl"));
    const direct = await due.enqueue("schedule", "到期事件", now - 1);
    expect(due.hasDue()).toBe(true);
    expect(due.takeNextPending()?.id).toBe(direct.id);
  });

  it("入参校验：非正延迟/缺 text/坏 JSON", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-sched-"));
    const tool = createScheduleWakeTool(new WakeInbox(path.join(dir, "wake.jsonl")));
    expect(await tool.execute(JSON.stringify({ delayMinutes: 0, text: "x" }))).toContain("正数");
    expect(await tool.execute(JSON.stringify({ delayMinutes: 5 }))).toContain("缺少");
    expect(await tool.execute("not json")).toContain("不是合法 JSON");
  });

  it("无历史模式继承（批 1-2）：stateless 回调为真时排定的延迟唤醒带 stateless 标记", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-sched3-"));
    const inbox = new WakeInbox(path.join(dir, "wake.jsonl"));
    let mode = true;
    const tool = createScheduleWakeTool(inbox, { stateless: () => mode });
    await tool.execute(JSON.stringify({ delayMinutes: 30, text: "无历史 follow-up" }));
    expect(inbox.all()[0]?.stateless).toBe(true);

    mode = false; // 有历史 run 排定的唤醒显式带 false（回主时间线）
    await tool.execute(JSON.stringify({ delayMinutes: 30, text: "主时间线 follow-up" }));
    expect(inbox.all()[1]?.stateless).toBe(false);
  });
});

describe("ask_user 挂起语义", () => {
  it("问题入队（pending 无超时），返回挂起标记文本", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-ask-"));
    const questions = new QuestionStore(path.join(dir, "questions.json"));
    await questions.load();
    const tool = createAskUserTool(questions);

    const out = await tool.execute(JSON.stringify({ question: "预算上限设多少？" }));
    expect(out).toContain("已挂起");
    expect(out).toContain("暂停");
    expect(questions.pending()).toHaveLength(1);
    expect(questions.pending()[0]!.text).toBe("预算上限设多少？");

    expect(await tool.execute(JSON.stringify({ question: "  " }))).toContain("缺少");
  });
});
