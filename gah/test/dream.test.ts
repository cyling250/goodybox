// 做梦 v1 用例（T-127 批 4）：游标过滤与重叠、渲染截断、切块边界、空输入、
// 证据校验正反例、JSON 提取、state 读写推进、快照保留 7 份、整周期两段式
//（FakeProvider：计划轮出 JSON 计划 → 执行轮回 applied）
import { mkdtemp, mkdir, readFile, readdir, writeFile, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import {
  chunkRows,
  collectDreamRows,
  CHUNK_CAP_CHARS,
  OVERLAP_MS,
  RENDER_CAPS,
  type DreamRow,
} from "../src/dream/collect.ts";
import {
  DREAM_SNAPSHOT_KEEP,
  extractJsonBlock,
  listSnapshots,
  runDreamCycle,
  snapshotMemory,
  validatePlan,
  type DreamReport,
} from "../src/dream/dream.ts";
import { readDreamState, sameLocalDay, writeDreamState } from "../src/dream/state.ts";
import { createFsTool, resolveWithin } from "../src/tools/fs.ts";
import type { RunDb } from "../src/db/db.ts";
import type { ChatMessage, ChatProvider, TurnResult } from "../src/provider/types.ts";

class ScriptedProvider implements ChatProvider {
  script: TurnResult[];
  calls: ChatMessage[][] = [];
  constructor(script: TurnResult[]) {
    this.script = script;
  }
  async turn(messages: ChatMessage[]): Promise<TurnResult> {
    this.calls.push([...messages]);
    return this.script.shift()!;
  }
}

const turn = (message: TurnResult["message"]): TurnResult => ({
  finishReason: "stop",
  usage: { promptTokens: 10, completionTokens: 2 },
  message,
});

const tmpHome = async (): Promise<string> => mkdtemp(path.join(tmpdir(), "gah-dream-"));

describe("collectDreamRows 收集", () => {
  it("游标过滤与 10 分钟重叠：游标之前的行不取，重叠窗内的行取", async () => {
    const home = await tmpHome();
    const now = Date.now();
    const line = (tsMs: number, text: string): string =>
      JSON.stringify({ type: "message", tsMs, message: { role: "user", content: text } }) + "\n";
    await writeFile(
      path.join(home, "session.jsonl"),
      line(now - 3600_000, "一小时前（应被游标滤掉）") +
        line(now - OVERLAP_MS - 1000, "重叠窗起点外 1 秒（取——>since）") +
        line(now - 1000, "刚刚"),
      "utf8",
    );
    const rows = collectDreamRows(home, now - 1800_000); // 游标 30 分钟前
    expect(rows.map((r) => r.text)).toHaveLength(2); // 一小时前的被滤掉
    expect(rows[0].tsMs).toBeLessThanOrEqual(rows[1].tsMs); // 升序
  });

  it("只取 message 与 run-failed：session-compacted 与 run-finished 不进转录", async () => {
    const home = await tmpHome();
    const now = Date.now();
    await writeFile(
      path.join(home, "session.jsonl"),
      JSON.stringify({ type: "meta", tsMs: now, meta: { event: "session-compacted", messages: [] } }) + "\n" +
      JSON.stringify({ type: "meta", tsMs: now, meta: { event: "run-finished", runId: "r1" } }) + "\n" +
      JSON.stringify({ type: "meta", tsMs: now + 1, meta: { event: "run-failed", runId: "r2", error: "HTTP 500" } }) + "\n",
      "utf8",
    );
    const rows = collectDreamRows(home, now - 3600_000);
    expect(rows).toHaveLength(1);
    expect(rows[0].text).toContain("run-failed");
    expect(rows[0].text).toContain("HTTP 500");
  });

  it("对话与归档件同取（chat.jsonl + chat/archive/*.jsonl）", async () => {
    const home = await tmpHome();
    const now = Date.now();
    await mkdir(path.join(home, "chat", "archive"), { recursive: true });
    await writeFile(
      path.join(home, "chat.jsonl"),
      JSON.stringify({ type: "message", tsMs: now - 2000, message: { role: "user", content: "对话集" } }) + "\n",
      "utf8",
    );
    await writeFile(
      path.join(home, "chat", "archive", "chat-20261206-010000.jsonl"),
      JSON.stringify({ type: "message", tsMs: now - 4000, message: { role: "assistant", content: "归档集" } }) + "\n",
      "utf8",
    );
    const rows = collectDreamRows(home, now - 3600_000);
    expect(rows.map((r) => r.text).join("\n")).toContain("对话集");
    expect(rows.map((r) => r.text).join("\n")).toContain("归档集");
  });

  it("渲染截断：user 600 / 管家 800 / 工具入参 300 / 工具结果 200", async () => {
    const home = await tmpHome();
    const now = Date.now();
    await writeFile(
      path.join(home, "session.jsonl"),
      JSON.stringify({ type: "message", tsMs: now, message: { role: "user", content: "u".repeat(1000) } }) + "\n" +
      JSON.stringify({ type: "message", tsMs: now, message: { role: "assistant", content: "a".repeat(1500) } }) + "\n" +
      JSON.stringify({
        type: "message", tsMs: now,
        message: { role: "assistant", content: null, tool_calls: [{ id: "c", type: "function", function: { name: "fs", arguments: `{"p":"${"x".repeat(500)}"}` } }] },
      }) + "\n" +
      JSON.stringify({ type: "message", tsMs: now, message: { role: "tool", name: "fs", content: "r".repeat(900) } }) + "\n",
      "utf8",
    );
    const rows = collectDreamRows(home, now - 3600_000);
    const all = rows.map((r) => r.text).join("\n");
    expect(all).toContain("…"); // 有截断标记
    const userLine = rows.find((r) => r.text.includes("user:"))!.text;
    expect(userLine.length).toBeLessThan("[HH:mm] user: ".length + RENDER_CAPS.user + 5);
    const toolLine = rows.find((r) => r.text.includes("工具结果"))!.text;
    expect(toolLine.length).toBeLessThan(RENDER_CAPS.toolResult + 60);
  });
});

describe("chunkRows 切块", () => {
  const row = (tsMs: number, len: number): DreamRow => ({
    tsMs,
    text: "r".repeat(len),
  });

  it("按行累积到上限切块、不跨行切；空输入 → 空数组", () => {
    expect(chunkRows([])).toEqual([]);
    const rows = Array.from({ length: 30 }, (_, i) => row(i, Math.ceil(CHUNK_CAP_CHARS / 8)));
    const chunks = chunkRows(rows);
    expect(chunks.length).toBeGreaterThan(1);
    for (const c of chunks) {
      expect(c.text.length).toBeLessThanOrEqual(CHUNK_CAP_CHARS + Math.ceil(CHUNK_CAP_CHARS / 8) + 2); // 单行超限独立成块
    }
    // 块序与游标推进字段
    expect(chunks[0].startTsMs).toBeLessThanOrEqual(chunks[0].endTsMs);
    expect(chunks[chunks.length - 1].endTsMs).toBe(rows[rows.length - 1].tsMs);
  });
});

describe("extractJsonBlock 提取", () => {
  it("围栏块 / 裸 JSON / 垃圾输出", () => {
    const fenced = extractJsonBlock('前言\n```json\n{"added":[{"note":"m.md"}]}\n```\n后语');
    expect(fenced).toEqual({ added: [{ note: "m.md" }] });
    const bare = extractJsonBlock('{"corrected":[]} 尾随文字');
    expect(bare).toEqual({ corrected: [] });
    expect(extractJsonBlock("我不确定，无法输出计划")).toBeNull();
    expect(extractJsonBlock("```json\n{broken\n```")).toBeNull();
  });
});

describe("validatePlan 证据校验", () => {
  const transcript =
    "user 决定把日报改成追加写，理由是输出费用占了大头。\n" +
    "管家调用了 goodybox_activity_daily，带 since=2026-12-06 19:00。";

  it("逐字原文通过（空白归一、跨行断句）", () => {
    const { plan, dropped } = validatePlan(
      {
        added: [{ note: "memory/费用.md", summary: "日报改追加写", evidence: "决定把日报改成追加写，理由是输出费用占了大头" }],
        unresolved: [{ question: "要不要换便宜模型", evidence: transcript.slice(0, 40) }],
      },
      transcript,
    );
    expect(dropped).toBe(0);
    expect(plan.added).toHaveLength(1);
    expect(plan.unresolved).toHaveLength(1);
  });

  it("改写不通过：证据被概括/改写 → 丢弃计数", () => {
    const { plan, dropped } = validatePlan(
      { added: [{ note: "m.md", summary: "x", evidence: "用户觉得输出太贵了（概括改写）" }] },
      transcript,
    );
    expect(dropped).toBe(1);
    expect(plan.added).toHaveLength(0);
  });

  it("短证据（<12 字符）与空证据不算", () => {
    const { plan, dropped } = validatePlan(
      {
        added: [{ note: "m.md", summary: "a", evidence: "太短" }],
        corrected: [{ note: "m.md", before: "b", after: "a", evidence: "" }],
      },
      transcript,
    );
    expect(dropped).toBe(2);
    expect(plan.added).toHaveLength(0);
    expect(plan.corrected).toHaveLength(0);
  });

  it("archived 不需要证据；note 缺失不收", () => {
    const { plan, dropped } = validatePlan(
      {
        archived: [
          { note: "memory/旧主题.md", reason: "纯过程" },
          { reason: "无 note 不收" },
        ],
      },
      transcript,
    );
    expect(dropped).toBe(0);
    expect(plan.archived).toHaveLength(1);
  });
});

describe("dream/state.json", () => {
  it("读写与默认档；sameLocalDay 同日判定", async () => {
    const home = await tmpHome();
    expect(readDreamState(home)).toEqual({ cursorTsMs: 0, lastRunAtMs: 0 });
    writeDreamState(home, { cursorTsMs: 123, lastRunAtMs: 456 });
    expect(readDreamState(home)).toEqual({ cursorTsMs: 123, lastRunAtMs: 456 });
    const noon = new Date(2026, 11, 22, 12, 0, 0).getTime();
    expect(sameLocalDay(noon, noon - 3600_000)).toBe(true);
    expect(sameLocalDay(noon, noon - 26 * 3600_000)).toBe(false);
  });
});

describe("snapshotMemory 快照", () => {
  it("整体拷贝 + 只留最近 7 份", async () => {
    const home = await tmpHome();
    await mkdir(path.join(home, "memory"), { recursive: true });
    await writeFile(path.join(home, "memory", "MEMORY.md"), "# 索引\n", "utf8");
    for (let i = 0; i < DREAM_SNAPSHOT_KEEP + 2; i++) {
      snapshotMemory(home, Date.now() + i * 1000);
      await new Promise((r) => setTimeout(r, 5)); // 文件名秒级戳——错开
    }
    const snaps = listSnapshots(home);
    expect(snaps).toHaveLength(DREAM_SNAPSHOT_KEEP);
    // 最新一份有记忆文件
    const newest = snaps[snaps.length - 1];
    expect(await readFile(path.join(home, "dream", "snapshots", newest, "MEMORY.md"), "utf8")).toContain("索引");
  });
});

describe("runDreamCycle 整周期", () => {
  it("计划→校验→执行→游标推进→runs 两行→报告落盘", async () => {
    const home = await tmpHome();
    const now = Date.now();
    await mkdir(path.join(home, "memory"), { recursive: true });
    await writeFile(path.join(home, "memory", "MEMORY.md"), "# 索引\n", "utf8");
    const evidence = "决定把日报改成追加写，这是逐字证据句子，用于证据校验";
    await writeFile(
      path.join(home, "session.jsonl"),
      JSON.stringify({ type: "message", tsMs: now - 5000, message: { role: "user", content: evidence } }) + "\n",
      "utf8",
    );
    const provider = new ScriptedProvider([
      turn({
        role: "assistant",
        content:
          "```json\n" +
          JSON.stringify({
            corrected: [],
            added: [{ note: "memory/日报.md", summary: "日报改追加写", evidence }],
            archived: [],
            unresolved: [],
          }) +
          "\n```",
      }),
      turn({ role: "assistant", content: '{"applied":["memory/日报.md 写入新增小节"],"skipped":[]}' }),
    ]);
    const runDb = (await import("../src/db/db.ts")).RunDb;
    const db = new runDb(path.join(home, "gah.db"));
    const usages: string[] = [];
    const report = await runDreamCycle({
      home,
      provider,
      config: { enabled: true, cron: "30 3 * * *", maxChunks: 4 },
      runDb: db,
      recordUsage: (kind) => usages.push(kind),
    });

    expect(report.chunksProcessed).toBe(1);
    expect(report.added).toBe(1);
    expect(report.droppedByEvidence).toBe(0);
    expect(report.applied).toEqual(["memory/日报.md 写入新增小节"]);
    expect(usages).toEqual(["dream-plan", "dream-apply"]);
    // 游标推进
    expect(readDreamState(home).cursorTsMs).toBe(report.cursorToMs);
    expect(report.cursorToMs).toBeGreaterThan(0);
    // runs 两行（source=dream，done）
    const rows = db.queryRuns({ source: "dream" });
    expect(rows.map((r) => r.status)).toEqual(["done", "done"]);
    // 报告文件落盘
    const files = await readdir(path.join(home, "dream", "reports"));
    expect(files.some((f) => f.endsWith(".json"))).toBe(true);
    expect(files.some((f) => f.endsWith(".md"))).toBe(true);
    // 快照已建（有已校验计划 → 执行）
    expect(report.snapshot).toBeTruthy();
    // 计划轮的对话带系统提示与转录正文
    expect(provider.calls[0][0].role).toBe("system");
    expect(String(provider.calls[0][1].content)).toContain("逐字证据句子");
    db.close();
  });

  it("垃圾计划 → 本块不执行、无快照；无积压 → 静默零调用", async () => {
    const home = await tmpHome();
    const now = Date.now();
    await writeFile(
      path.join(home, "session.jsonl"),
      JSON.stringify({ type: "message", tsMs: now - 5000, message: { role: "user", content: "随便一条" } }) + "\n",
      "utf8",
    );
    const provider = new ScriptedProvider([turn({ role: "assistant", content: "我无法输出计划" })]);
    const { RunDb } = await import("../src/db/db.ts");
    const db = new RunDb(path.join(home, "gah.db"));
    const usages: string[] = [];
    const report = await runDreamCycle({
      home,
      provider,
      config: { enabled: true, cron: "30 3 * * *", maxChunks: 4 },
      runDb: db,
      recordUsage: (kind) => usages.push(kind),
    });
    expect(report.invalidPlans).toBe(1);
    expect(report.snapshot).toBeNull(); // 计划空 → 不执行不快照
    expect(usages).toEqual(["dream-plan"]); // 只跑了计划轮
    expect(readDreamState(home).cursorTsMs, "处理过仍推进游标").toBe(report.cursorToMs);

    // 无积压（游标推过全部行 + 重叠窗）→ 空报告、零模型调用
    writeDreamState(home, { cursorTsMs: now + OVERLAP_MS, lastRunAtMs: Date.now() });
    const provider2 = new ScriptedProvider([]);
    const report2 = await runDreamCycle({
      home,
      provider: provider2,
      config: { enabled: true, cron: "30 3 * * *", maxChunks: 4 },
      runDb: db,
      recordUsage: () => {},
    });
    expect(report2.chunksProcessed).toBe(0);
    expect(provider2.calls).toHaveLength(0);
    db.close();
  });
});

describe("fs 写范围门（做梦安全围栏）", () => {
  it("writeRoots 限 memory/：越界写拒绝、围栏内放行、只读模式写动作直接回错误", async () => {
    const home = await tmpHome();
    const scoped = createFsTool(home, { writeRoots: ["memory"] });
    const okWrite = await scoped.execute(
      JSON.stringify({ action: "write_file", path: "memory/notes.md", content: "x" }),
    );
    expect(okWrite).toContain("已写入");
    const outside = await scoped.execute(
      JSON.stringify({ action: "write_file", path: "outbox/evil.md", content: "x" }),
    );
    expect(outside).toContain("写范围仅限");
    const escape = await scoped.execute(
      JSON.stringify({ action: "write_file", path: "memory/../AGENTS.md", content: "x" }),
    );
    expect(escape).toContain("写范围仅限");
    // 读范围不变
    const read = await scoped.execute(JSON.stringify({ action: "read_file", path: "AGENTS.md" }));
    expect(read).toContain("错误：文件不存在或不可读"); // 读得到围栏全域（不存在是文件本身没有）

    const ro = createFsTool(home, { readOnly: true });
    const denied = await ro.execute(
      JSON.stringify({ action: "write_file", path: "memory/x.md", content: "x" }),
    );
    expect(denied).toContain("只读模式");
    const roRead = await ro.execute(JSON.stringify({ action: "read_file", path: "memory/notes.md" }));
    expect(roRead).toBe("x"); // 读不受限
  });
});

describe("报告读取", () => {
  it("latestReportFile / readReportFile 往返；无报告回 null", async () => {
    const home = await tmpHome();
    const { latestReportFile, readReportFile, writeReport } = await import("../src/dream/dream.ts");
    expect(latestReportFile(home)).toBeNull();
    const report = {
      startedAtMs: 1, finishedAtMs: 2, cycleId: "dream-test",
      chunksProcessed: 1, backlogChunks: 1, corrected: 0, added: 1, archived: 0,
      unresolved: 0, unresolvedQuestions: [], droppedByEvidence: 0, invalidPlans: 0,
      applied: ["a"], skipped: [],
      planTokens: 10, applyTokens: 5, cursorFromMs: 0, cursorToMs: 3, snapshot: null,
    } as DreamReport;
    writeReport(home, report);
    const file = latestReportFile(home);
    expect(file).toBe("dream-test.json");
    expect(readReportFile(home, file!)?.added).toBe(1);
  });
});

describe("清理", () => {
  it("临时目录由 mkdtemp 管理（此处仅占位防孤儿断言）", async () => {
    const home = await tmpHome();
    await rm(home, { recursive: true, force: true });
    expect(resolveWithin(home, "x.md")).toBeTruthy();
  });
});
