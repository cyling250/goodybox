// 排空循环单飞用例（T-127 批 1-1，P-119 回归）：并发触发不重入、
// 每条目只执行一次；配合取即认领，窗口期内重复踢排空不再重复执行。
import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { createDrainer } from "../src/session/drainer.ts";
import { WakeInbox } from "../src/session/inbox.ts";

describe("createDrainer 排空单飞", () => {
  it("runOne 挂起期间并发触发三次：每条目只执行一次、按序不重复", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-drain-"));
    const inbox = new WakeInbox(path.join(dir, "wake.jsonl"));
    await inbox.load();
    for (const t of ["任务甲", "任务乙", "任务丙"]) {
      await inbox.enqueue("schedule", t);
    }

    const executed: string[] = [];
    let release!: () => void;
    const gate = new Promise<void>((resolve) => {
      release = resolve;
    });
    const drain = createDrainer(inbox, async (item) => {
      executed.push(item.text);
      if (item.text === "任务甲") await gate; // 第一件挂起，制造排空窗口
    });

    const first = drain();
    await new Promise((r) => setTimeout(r, 20)); // 让甲被认领进入挂起
    // 窗口期内入箱回调/节拍器再踢两次——都该让位给在跑的那轮
    const second = drain();
    const third = drain();
    release();
    await Promise.all([first, second, third]);

    expect(executed).toEqual(["任务甲", "任务乙", "任务丙"]); // 各恰一次
    // 认领后全部转 running（假 runOne 不收口终态——收口是 runWakeItem 的事）
    expect(inbox.all().every((i) => i.status === "running")).toBe(true);
  });

  it("空队列排空立即返回；新条目入箱后可再排空", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-drain2-"));
    const inbox = new WakeInbox(path.join(dir, "wake.jsonl"));
    await inbox.load();
    const executed: string[] = [];
    const drain = createDrainer(inbox, async (item) => {
      executed.push(item.text);
    });
    await drain();
    expect(executed).toEqual([]);
    await inbox.enqueue("manual", "后到的活");
    await drain();
    expect(executed).toEqual(["后到的活"]);
  });
});
