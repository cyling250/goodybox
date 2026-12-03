// CRON 五段解析器 + 用户任务存储用例（T-109 批3）
import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { cronMatches, parseCron } from "../src/schedule/cron.ts";
import { USER_TASKS_CAP, UserTaskStore } from "../src/schedule/usertasks.ts";

describe("parseCron/cronMatches", () => {
  const at = (y: number, mo: number, d: number, h: number, mi: number, wd?: number) => {
    const date = new Date(y, mo - 1, d, h, mi);
    if (wd !== undefined) expect(date.getDay()).toBe(wd);
    return date;
  };

  it("五段校验：段数/越界/坏字段抛错", () => {
    expect(() => parseCron("* * * *")).toThrow();
    expect(() => parseCron("60 * * * *")).toThrow(/min/);
    expect(() => parseCron("* 24 * * *")).toThrow(/hour/);
    expect(() => parseCron("* * 0 * *")).toThrow(/dom/);
    expect(() => parseCron("* * * 13 *")).toThrow(/mon/);
    expect(() => parseCron("* * * * 8")).toThrow(); // 8 无效（0-7，7 归 0）
    expect(() => parseCron("* * * * 7")).not.toThrow(); // 7=周日合法
    expect(() => parseCron("*/a * * * *")).toThrow();
  });

  it("通配/枚举/区间/步进", () => {
    // 每天 9:30
    expect(cronMatches("30 9 * * *", at(2026, 12, 3, 9, 30))).toBe(true);
    expect(cronMatches("30 9 * * *", at(2026, 12, 3, 9, 31))).toBe(false);
    // 工作日 9 点（周一~周五）
    expect(cronMatches("0 9 * * 1-5", at(2026, 12, 7, 9, 0, 1))).toBe(true); // 周一
    expect(cronMatches("0 9 * * 1-5", at(2026, 12, 6, 9, 0, 0))).toBe(false); // 周日
    // 每小时第 0 分钟（* / 0）
    expect(cronMatches("0 * * * *", at(2026, 12, 3, 17, 0))).toBe(true);
    expect(cronMatches("0 * * * *", at(2026, 12, 3, 17, 1))).toBe(false);
    // 步进：每 15 分钟
    expect(cronMatches("*/15 * * * *", at(2026, 12, 3, 9, 45))).toBe(true);
    expect(cronMatches("*/15 * * * *", at(2026, 12, 3, 9, 10))).toBe(false);
    // 枚举月份
    expect(cronMatches("0 0 1 1,6 *", at(2026, 1, 1, 0, 0))).toBe(true);
    expect(cronMatches("0 0 1 1,6 *", at(2026, 6, 1, 0, 0))).toBe(true);
    expect(cronMatches("0 0 1 1,6 *", at(2026, 3, 1, 0, 0))).toBe(false);
  });

  it("dom 与 dow 同时受限取或（标准语义）", () => {
    // 13 号 或 每周五
    const expr = "0 0 13 * 5";
    expect(cronMatches(expr, at(2026, 12, 4, 0, 0, 5))).toBe(true); // 周五
    expect(cronMatches(expr, at(2026, 1, 13, 0, 0, 2))).toBe(true); // 13 号
    expect(cronMatches(expr, at(2026, 12, 3, 0, 0, 4))).toBe(false); // 12/3 周四
  });
});

describe("UserTaskStore", () => {
  it("增删改查 + 冷恢复 + 上限 20", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-ut-"));
    const file = path.join(dir, "user-tasks.json");
    const a = new UserTaskStore(file);
    a.load();
    const t = a.add("工作日早报", "0 9 * * 1-5", "整理昨日工作要点");
    expect(t.enabled).toBe(true);
    expect(() => a.add("", "0 9 * * *", "x")).toThrow(/名称/);
    expect(() => a.add("坏 cron", "99 99 * * *", "x")).toThrow();
    for (let i = 0; i < 19; i++) a.add(`任务${i}`, "0 12 * * *", `p${i}`);
    expect(() => a.add("超限", "0 12 * * *", "x")).toThrow(/上限/);

    a.update(t.id, { cron: "30 8 * * *", enabled: false });
    expect(a.get(t.id)?.cron).toBe("30 8 * * *");
    expect(a.get(t.id)?.enabled).toBe(false);

    const b = new UserTaskStore(file);
    b.load();
    expect(b.all().length).toBe(USER_TASKS_CAP);
    expect(b.get(t.id)?.cron).toBe("30 8 * * *");

    expect(b.remove(t.id)).toBe(true);
    expect(b.get(t.id)).toBeUndefined();
  });

  it("markFired 记录并持久化", async () => {
    const dir = await mkdtemp(path.join(tmpdir(), "gah-ut2-"));
    const file = path.join(dir, "user-tasks.json");
    const a = new UserTaskStore(file);
    a.load();
    const t = await Promise.resolve(a.add("提醒", "*/5 * * * *", "喝水"));
    a.markFired(t.id, 12345);
    const b = new UserTaskStore(file);
    b.load();
    expect(b.get(t.id)?.lastFireMs).toBe(12345);
  });
});
