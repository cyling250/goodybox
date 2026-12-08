// 日预算熔断用例（T-127 批 3）：两道闸（预算/账户）、每道闸每天至多一条
// 通知、任一次成功解锁、dailyCny=0 关预算闸、非账户错误不上锁
import { describe, expect, it } from "vitest";
import { ProviderError } from "../src/provider/provider.ts";
import { createBudgetGuard } from "../src/usage/budget.ts";

describe("createBudgetGuard", () => {
  it("预算闸：当日估算 ≥ dailyCny 拦下；首次 notice=true，同日第二条不再通知", () => {
    const g = createBudgetGuard({ dailyCny: 2 });
    const ok = g.gate(1.9);
    expect(ok.blocked).toBe(false);
    const first = g.gate(2.0);
    expect(first.blocked).toBe(true);
    expect(first.cause).toBe("budget");
    expect(first.notice).toBe(true);
    const second = g.gate(2.5);
    expect(second.blocked).toBe(true);
    expect(second.notice, "同日第二条不再通知").toBe(false);
  });

  it("dailyCny=0 关预算闸（账户闸仍生效）", () => {
    const g = createBudgetGuard({ dailyCny: 0 });
    expect(g.gate(999).blocked).toBe(false);
    const lock = g.noteProviderError(new ProviderError("HTTP 402：Insufficient Balance", 402, false));
    expect(lock.blocked).toBe(true);
    expect(g.gate(999).blocked).toBe(true);
  });

  it("账户闸：402 上锁，每天一条通知；成功调用解锁；非账户错误不锁", () => {
    const g = createBudgetGuard({ dailyCny: 2 });
    const netErr = g.noteProviderError(new ProviderError("网络错误：ECONNRESET", null, true));
    expect(netErr.blocked).toBe(false);
    expect(g.isLocked()).toBe(false);

    const first = g.noteProviderError(new ProviderError("HTTP 402：Insufficient Balance", 402, false));
    expect(first.blocked).toBe(true);
    expect(first.cause).toBe("account");
    expect(first.notice).toBe(true);
    const second = g.noteProviderError(new ProviderError("HTTP 402", 402, false));
    expect(second.notice).toBe(false); // 同日第二条不通知

    g.noteSuccess(); // 任一次成功调用解锁
    expect(g.isLocked()).toBe(false);
    expect(g.gate(0).blocked).toBe(false);

    // 401/403 同样上锁；错误形态被包装（无 status）时文案兜底
    expect(g.noteProviderError(new ProviderError("HTTP 401：auth", 401, false)).blocked).toBe(true);
    g.noteSuccess();
    expect(g.noteProviderError(new Error("HTTP 403：forbidden from retry wrapper")).blocked).toBe(true);
    g.noteSuccess();

    // 跨天：换日通知重新算（注入时钟）
    let nowMs = Date.now();
    const g2 = createBudgetGuard({ dailyCny: 2, nowMs: () => nowMs });
    g2.noteProviderError(new ProviderError("HTTP 402", 402, false));
    const day2 = g2.noteProviderError(new ProviderError("HTTP 402", 402, false));
    expect(day2.notice).toBe(false);
    nowMs += 26 * 3600_000; // 次日
    const day3 = g2.noteProviderError(new ProviderError("HTTP 402", 402, false));
    expect(day3.notice, "跨天通知重置").toBe(true);
  });

  it("gate 与锁并存：锁优先于预算判定", () => {
    const g = createBudgetGuard({ dailyCny: 2 });
    g.noteProviderError(new ProviderError("HTTP 402", 402, false));
    const gate = g.gate(0);
    expect(gate.blocked).toBe(true);
    expect(gate.cause).toBe("account");
  });
});
