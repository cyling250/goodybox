// 记忆种子/outbox 回复用例：仅缺才建、已有不触碰、回复落盘上限截断
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { ensureMemorySeed, memoryLineCount, memorySeedText } from "../src/memory/seed.ts";
import { writeOutboxFailure, writeOutboxReply } from "../src/outbox/reply.ts";

describe("ensureMemorySeed", () => {
  it("仅缺才建：首启播种含自我定位与看板指引；已有记忆永不触碰", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-seed-"));
    expect(ensureMemorySeed(home)).toBe(true);
    expect(existsSync(path.join(home, "memory", "MEMORY.md"))).toBe(true);
    const seeded = readFileSync(path.join(home, "memory", "MEMORY.md"), "utf8");
    expect(seeded).toContain("GAH 管家");
    expect(seeded).toContain("outbox");

    // 二次启动不覆盖；用户改写也保留
    writeFileSync(path.join(home, "memory", "MEMORY.md"), "我自己的记忆", "utf8");
    expect(ensureMemorySeed(home)).toBe(false);
    expect(readFileSync(path.join(home, "memory", "MEMORY.md"), "utf8")).toBe("我自己的记忆");
  });

  it("memoryLineCount：无文件 0；有文件按行计", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-seed-"));
    expect(memoryLineCount(home)).toBe(0);
    ensureMemorySeed(home);
    expect(memoryLineCount(home)).toBe(memorySeedText(new Date()).split("\n").length);
    mkdirSync(path.join(home, "memory"), { recursive: true });
  });
});

describe("writeOutboxReply", () => {
  it("写「回复-<runId8>.md」，长回复截断标注", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-reply-"));
    const name = writeOutboxReply(home, "abcdef12-3456", "manual", "办完了：已写入笔记。");
    expect(name).toBe("回复-abcdef12.md");
    const body = readFileSync(path.join(home, "outbox", name), "utf8");
    expect(body).toContain("办完了");
    expect(body).toContain("manual");

    const long = "x".repeat(5000);
    const longName = writeOutboxReply(home, "99998888-1111", "answer", long);
    const longBody = readFileSync(path.join(home, "outbox", longName), "utf8");
    expect(longBody).toContain("已截断");
    expect(longBody.length).toBeLessThan(long.length);
  });
});

// ---- R5-T03（运行 #5 批 D）追加：writeOutboxFailure 直测（此前全库零测试
// 引用）。对照上方 writeOutboxReply 用例风格：文件名含 kind、正文 2000 截断、
// markdown 代码围栏完整。----
describe("writeOutboxFailure", () => {
  it("写「失败-<kind>-<runId8>.md」：围栏完整、错误 trim 入正文、多行原样保留", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-fail-"));
    const name = writeOutboxFailure(home, "记录归纳", "abcdef12-3456", "  ProviderError: 网络错误  ");
    expect(name).toBe("失败-记录归纳-abcdef12.md");
    const body = readFileSync(path.join(home, "outbox", name), "utf8");
    expect(body).toContain("# 记录归纳定时任务失败（run abcdef12）");
    expect(body).toContain("时间：");
    // 错误文本 trim 后落在代码围栏内（``` 开、``` 闭各一道）
    expect(body).toContain("```\nProviderError: 网络错误\n```");
    expect(body.endsWith("\n```\n")).toBe(true);
    // 多行错误在围栏内原样保留（气泡点开可读全貌）
    const multi = writeOutboxFailure(home, "月报探查", "11112222-3333", "line1\nline2");
    expect(readFileSync(path.join(home, "outbox", multi), "utf8")).toContain("```\nline1\nline2\n```");
  });

  it("错误超 2000 字符截断（FAILURE_BODY_CAP）：截点之前保留、之后丢弃", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-fail2-"));
    const err = "A".repeat(2000) + "B".repeat(800);
    const name = writeOutboxFailure(home, "待办自动管理", "99998888-1111", err);
    expect(name).toBe("失败-待办自动管理-99998888.md");
    const body = readFileSync(path.join(home, "outbox", name), "utf8");
    expect(body).toContain("A".repeat(2000)); // 截点之前全量保留
    expect(body.includes("BBBB")).toBe(false); // 截点之后不落盘
    expect(body.length).toBeLessThan(err.length);
  });
});
