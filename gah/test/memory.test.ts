// 记忆种子/outbox 回复用例：仅缺才建、已有不触碰、回复落盘上限截断
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { ensureMemorySeed, memoryLineCount, memorySeedText } from "../src/memory/seed.ts";
import { writeOutboxReply } from "../src/outbox/reply.ts";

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
