// obs 用例：工具统计（错误：前缀识别）/ 三件套调度统计 / 落盘回放重建 /
// 大小轮转（只留一代旧档）。可观测性是用户知情权，统计错了等于没看。
import { existsSync } from "node:fs";
import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { ObsLog, scheduleKind } from "../src/obs/obs.ts";

const ev = (
  seq: number,
  type: string,
  runId: string | undefined,
  data: unknown,
  tsMs = 1000,
) => ({ seq, type, tsMs, runId, data });

const MONTHLY_PROMPT = "这是 GoodyBox 预置的月报探查任务（每天晚上一次）。请：……";
const DIGEST_PROMPT = "这是 GoodyBox 预置的定时归纳任务，供桌面日历展示今日摘要。请：……";
const TODO_PROMPT = "这是 GoodyBox 预置的待办自动管理任务（每小时）。请：……";

// T-127 批 2 两件套口径：C++ builtinTaskText 生成的归纳任务全文骨架（含
// 待办附加段）——识别词「定时归纳」必须命中记录归纳，且附加段里的「整理
// 待办」不得触发「待办自动管理」误判（独立待办任务已退役）
const MERGED_DIGEST_PROMPT =
  "今天是 2026-12-06（当地时间，下同），不是任何其他日期。当前时刻 21:00。\n" +
  "上次归纳时刻：2026-12-06 19:00（本次只归纳此后的活动）。\n" +
  "这是 GoodyBox 预置的定时归纳任务（每两小时一次），供桌面日历展示今日摘要。请：\n" +
  "1) 调 goodybox_activity_daily 取活动增量——since 参数传上文「上次归纳时刻」；\n" +
  "另外请顺手整理待办：\n" +
  "1) 结合上面已取的活动数据与今日日报，调 goodybox_todo_list 看今天起未来 7 天的已有待办；\n" +
  "收尾：用一段话总结——本次日报补充了什么时段、提交了哪些待办提案及 reason 要点、核对后无需变更的事项；不要提问。";

async function obsDir(): Promise<string> {
  return mkdtemp(path.join(tmpdir(), "gah-obs-"));
}

describe("scheduleKind", () => {
  it("三件套按措辞判别；手动/对话文本不误判", () => {
    expect(scheduleKind(MONTHLY_PROMPT)).toBe("月报探查");
    expect(scheduleKind(DIGEST_PROMPT)).toBe("记录归纳");
    expect(scheduleKind(TODO_PROMPT)).toBe("待办自动管理");
    expect(scheduleKind("帮我看看今天日历上有什么")).toBeNull();
  });

  it("两件套新措辞（批 2）：合并待办的归纳任务判记录归纳，不误判待办/月报", () => {
    expect(scheduleKind(MERGED_DIGEST_PROMPT)).toBe("记录归纳");
    expect(scheduleKind(MERGED_DIGEST_PROMPT), "含「整理待办」不得触发独立待办识别")
      .not.toBe("待办自动管理");
  });
});

describe("ObsLog", () => {
  it("工具统计：调用计数、错误：前缀识别、最近报错留痕", async () => {
    const dir = await obsDir();
    const log = new ObsLog(dir);
    log.load();
    log.record(ev(1, "tool-call", "r1", { turn: 1, name: "goodybox_todo_list", arguments: "{}" }, 1000));
    log.record(ev(2, "tool-call", "r1", { turn: 1, name: "fs", arguments: "{\"action\":\"read\"}" }, 1001));
    log.record(ev(3, "tool-result", "r1", { turn: 1, name: "fs", result: "错误：ENOENT" }, 1002));
    log.record(ev(4, "tool-result", "r1", { turn: 1, name: "goodybox_todo_list", result: "[]" }, 1003));

    const snap = log.snapshot();
    const fs = snap.tools.find((t) => t.name === "fs")!;
    expect(fs.calls).toBe(1);
    expect(fs.errors).toBe(1);
    expect(fs.lastError).toContain("ENOENT");
    const todo = snap.tools.find((t) => t.name === "goodybox_todo_list")!;
    expect(todo.calls).toBe(1);
    expect(todo.errors).toBe(0);
    // 按最近「调用」排序（tool-call 时间口径）：fs（1001）在前
    expect(snap.tools[0].name).toBe("fs");
  });

  it("三件套统计：run-started 关联 runId，finished/error 分账", async () => {
    const dir = await obsDir();
    const log = new ObsLog(dir);
    log.load();
    log.record(ev(1, "run-started", "r1", { userText: MONTHLY_PROMPT }, 1000));
    log.record(ev(2, "run-error", "r1", { turn: 1, error: "第 1 轮模型调用失败：401" }, 1001));
    log.record(ev(3, "run-started", "r2", { userText: DIGEST_PROMPT }, 1002));
    log.record(ev(4, "run-finished", "r2", { turns: 2, reply: "本小时无新增活动" }, 1003));
    // 对话 run（非三件套措辞）不进调度统计
    log.record(ev(5, "run-started", "r3", { userText: "帮我记个事" }, 1004));
    log.record(ev(6, "run-error", "r3", { error: "超时" }, 1005));

    const snap = log.snapshot();
    const monthly = snap.schedules.find((s) => s.kind === "月报探查")!;
    expect(monthly.runs).toBe(0);
    expect(monthly.errors).toBe(1);
    expect(monthly.lastError).toContain("401");
    const digest = snap.schedules.find((s) => s.kind === "记录归纳")!;
    expect(digest.runs).toBe(1);
    expect(digest.lastReply).toBe("本小时无新增活动");
    expect(snap.schedules).toHaveLength(2);
  });

  it("落盘回放：重启（新实例 load）后统计与事件历史仍在", async () => {
    const dir = await obsDir();
    const log = new ObsLog(dir);
    log.load();
    log.record(ev(1, "run-started", "r1", { userText: TODO_PROMPT }, 1000));
    log.record(ev(2, "run-finished", "r1", { turns: 1, reply: "无代办变化" }, 1001));
    log.record(ev(3, "tool-call", "r1", { turn: 1, name: "goodybox_todo_add", arguments: "{}" }, 1002));

    const reborn = new ObsLog(dir);
    reborn.load();
    const snap = reborn.snapshot();
    expect(snap.tools.find((t) => t.name === "goodybox_todo_add")?.calls).toBe(1);
    expect(snap.schedules.find((s) => s.kind === "待办自动管理")?.runs).toBe(1);
    expect(snap.events).toHaveLength(3);
  });

  it("超长参数/结果截断落盘（PAYLOAD_CAP 口径）", async () => {
    const dir = await obsDir();
    const log = new ObsLog(dir);
    log.load();
    log.record(ev(1, "tool-result", "r1", { turn: 1, name: "fs", result: "x".repeat(9000) }, 1000));
    const reborn = new ObsLog(dir);
    reborn.load();
    const stored = reborn.snapshot().calls[0].data as { result: string };
    expect(stored.result.length).toBeLessThan(9000);
    expect(stored.result.endsWith("…[截断]")).toBe(true);
  });

  it("大小轮转：超阈值移旧档只留一代，回放不串档", async () => {
    const dir = await obsDir();
    // rotateBytes=1 → 每条都触发轮转：任意时刻 old=上一条、current=本条（确定性）
    const log = new ObsLog(dir, { rotateBytes: 1 });
    log.load();
    for (let i = 1; i <= 10; i++) {
      log.record(ev(i, "tool-call", "r", { turn: 1, name: `tool-${i}`, arguments: "{}" }, 1000 + i));
    }
    expect(existsSync(path.join(dir, "events.old.jsonl"))).toBe(true);
    const reborn = new ObsLog(dir);
    reborn.load();
    // 单代旧档设计：只回放 old+current 各一条（观测历史允许有损，2MB≈万条级）
    expect(reborn.snapshot().events).toHaveLength(2);
    expect(reborn.snapshot().tools).toHaveLength(2);
    // 继续写第二轮：old 被整档替换（不叠加不串档）
    for (let i = 11; i <= 20; i++) {
      log.record(ev(i, "tool-call", "r", { turn: 1, name: `tool-${i}`, arguments: "{}" }, 1000 + i));
    }
    const reborn2 = new ObsLog(dir);
    reborn2.load();
    expect(reborn2.snapshot().events).toHaveLength(2);
    // 按最近调用排序：20（1020）在前
    expect(reborn2.snapshot().tools.map((t) => t.name)).toEqual(["tool-20", "tool-19"]);
  });
});
