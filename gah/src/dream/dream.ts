// ============================================================
// 做梦 v1 编排（T-127 批 4）：离线记忆整备两段式——
//   计划（只读）：独立 AgentLoop，fs 只读 + grep，≤4 轮 → JSON 修改计划
//   证据校验（代码，确定性）：corrected/added/unresolved 的 evidence 逐字
//     出现在本块转录里（空白归一取前 60 字符子串；<12 字符不算），
//     对不上即丢弃并计数——宁可少记，不可错记
//   执行（只写）：fs 写范围限 memory/ + grep，≤10 轮；只喂已校验条目
// 安全：执行前 memory/ 整体快照到 dream/snapshots/<时刻>/（留最近 7 份，
// 回滚 = 拷回）；归档 = 剪切式移 memory/archive/（提示词约束，不删历史）。
// 用量走批 3 记账（dream-plan / dream-apply）；报告落 dream/reports/。
// ============================================================

import { cpSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from "node:fs";
import path from "node:path";
import { AgentLoop, type RunEvent } from "../loop/loop.ts";
import { createFsTool } from "../tools/fs.ts";
import { createGrepTool } from "../tools/grep.ts";
import { buildSystemPrompt } from "../prompt/prompt.ts";
import { writeOutboxNotice } from "../outbox/reply.ts";
import type { Feed } from "../feed/feed.ts";
import type { ChatProvider } from "../provider/types.ts";
import type { RunDb } from "../db/db.ts";
import { chunkRows, collectDreamRows } from "./collect.ts";
import { APPLY_PROMPT, PLAN_PROMPT, applyUserText, planUserText } from "./prompts.ts";
import { readDreamState, writeDreamState } from "./state.ts";

export interface DreamConfig {
  /** 夜间自动做梦开关（默认 false——先网页手动验收，无误后再开） */
  enabled: boolean;
  cron: string;
  maxChunks: number;
}

export const DEFAULT_DREAM_CONFIG: DreamConfig = {
  enabled: false,
  cron: "30 3 * * *",
  maxChunks: 4,
};

// ---- 计划 JSON 形态（与 PLAN_PROMPT 输出契约一致）----
export interface DreamPlan {
  corrected: Array<{ note: string; before: string; after: string; evidence: string }>;
  added: Array<{ note: string; summary: string; evidence: string }>;
  archived: Array<{ note: string; reason: string }>;
  unresolved: Array<{ question: string; evidence: string }>;
}

export interface ValidatedPlan {
  plan: DreamPlan;
  /** 被证据校验丢弃的条数 */
  dropped: number;
}

const emptyPlan = (): DreamPlan => ({ corrected: [], added: [], archived: [], unresolved: [] });

const isNonEmpty = (p: DreamPlan): boolean =>
  p.corrected.length > 0 || p.added.length > 0 || p.archived.length > 0 || p.unresolved.length > 0;

// ---- JSON 提取：```json 围栏块优先，裸 {...} 兜底；垃圾输出回 null（不执行）----
export function extractJsonBlock(text: string): unknown | null {
  const fenced = /```(?:json)?\s*\n([\s\S]*?)```/i.exec(text);
  const candidates: string[] = [];
  if (fenced) candidates.push(fenced[1]);
  const brace = text.indexOf("{");
  if (brace >= 0) {
    // 从首个 { 起逐步延长到最后一个 }，取最长可解析段
    const end = text.lastIndexOf("}");
    if (end > brace) candidates.push(text.slice(brace, end + 1));
  }
  for (const c of candidates) {
    try {
      const parsed = JSON.parse(c) as unknown;
      if (parsed && typeof parsed === "object") return parsed;
    } catch {
      // 下一候选
    }
  }
  return null;
}

// ---- 证据校验（代码确定性，蓝图硬约束）----
const normalizeForMatch = (s: string): string => s.replace(/\s+/g, "");
const MIN_EVIDENCE_CHARS = 12;
const EVIDENCE_MATCH_CHARS = 60;

function evidenceOk(evidence: unknown, transcriptNorm: string): boolean {
  if (typeof evidence !== "string") return false;
  const trimmed = evidence.trim();
  if (trimmed.length < MIN_EVIDENCE_CHARS) return false; // 短证据不算
  const needle = normalizeForMatch(trimmed).slice(0, EVIDENCE_MATCH_CHARS);
  if (!needle) return false;
  return transcriptNorm.includes(needle);
}

/** 逐条校验计划：corrected/added/unresolved 需逐字证据，对不上丢弃并计数 */
export function validatePlan(raw: unknown, transcript: string): ValidatedPlan {
  const plan = emptyPlan();
  let dropped = 0;
  const transcriptNorm = normalizeForMatch(transcript);
  const o = (raw ?? {}) as Partial<DreamPlan>;
  const strArr = (v: unknown): string => (typeof v === "string" ? v : "");
  for (const e of Array.isArray(o.corrected) ? o.corrected : []) {
    const x = e as Partial<DreamPlan["corrected"][number]>;
    if (evidenceOk(x.evidence, transcriptNorm)) {
      plan.corrected.push({
        note: strArr(x.note), before: strArr(x.before),
        after: strArr(x.after), evidence: strArr(x.evidence),
      });
    } else dropped++;
  }
  for (const e of Array.isArray(o.added) ? o.added : []) {
    const x = e as Partial<DreamPlan["added"][number]>;
    if (evidenceOk(x.evidence, transcriptNorm)) {
      plan.added.push({ note: strArr(x.note), summary: strArr(x.summary), evidence: strArr(x.evidence) });
    } else dropped++;
  }
  for (const e of Array.isArray(o.archived) ? o.archived : []) {
    const x = e as Partial<DreamPlan["archived"][number]>;
    // 归档无证据要求（移动类操作可复核、可回滚）
    if (strArr(x.note)) plan.archived.push({ note: strArr(x.note), reason: strArr(x.reason) });
  }
  for (const e of Array.isArray(o.unresolved) ? o.unresolved : []) {
    const x = e as Partial<DreamPlan["unresolved"][number]>;
    if (evidenceOk(x.evidence, transcriptNorm)) {
      plan.unresolved.push({ question: strArr(x.question), evidence: strArr(x.evidence) });
    } else dropped++;
  }
  return { plan, dropped };
}

// ---- 快照：memory/ 整体拷 → dream/snapshots/<stamp>/，留最近 7 份 ----
export const DREAM_SNAPSHOT_KEEP = 7;

function snapshotStamp(nowMs: number): string {
  const d = new Date(nowMs);
  const pad = (n: number, w = 2) => String(n).padStart(w, "0");
  return (
    `${d.getFullYear()}${pad(d.getMonth() + 1)}${pad(d.getDate())}` +
    `-${pad(d.getHours())}${pad(d.getMinutes())}${pad(d.getSeconds())}`
  );
}

export function listSnapshots(home: string): string[] {
  const dir = path.join(home, "dream", "snapshots");
  if (!existsSync(dir)) return [];
  try {
    return readdirSync(dir).sort();
  } catch {
    return [];
  }
}

export function snapshotMemory(home: string, nowMs: number): string | null {
  const memoryDir = path.join(home, "memory");
  if (!existsSync(memoryDir)) return null;
  const baseStamp = snapshotStamp(nowMs);
  const root = path.join(home, "dream", "snapshots");
  mkdirSync(root, { recursive: true });
  let stamp = baseStamp;
  let seq = 2;
  // 同秒连拍防覆盖：既有快照不可变，冲突时顺延编号保留完整历史
  while (existsSync(path.join(root, stamp))) {
    stamp = `${baseStamp}-${String(seq).padStart(2, "0")}`;
    seq++;
  }
  const dest = path.join(root, stamp);
  cpSync(memoryDir, dest, { recursive: true });
  const all = listSnapshots(home);
  for (const old of all.slice(0, Math.max(0, all.length - DREAM_SNAPSHOT_KEEP))) {
    try {
      rmSync(path.join(home, "dream", "snapshots", old), { recursive: true, force: true });
    } catch {
      // 单份清理失败不影响本次
    }
  }
  return stamp;
}

// ---- 报告 ----
export interface DreamReport {
  startedAtMs: number;
  finishedAtMs: number;
  cycleId: string;
  chunksProcessed: number;
  backlogChunks: number;
  corrected: number;
  added: number;
  archived: number;
  unresolved: number;
  /** 悬而未决的问题原文（托盘通知与报告 md 用） */
  unresolvedQuestions: string[];
  droppedByEvidence: number;
  invalidPlans: number;
  applied: string[];
  skipped: Array<{ note: string; why: string }>;
  planTokens: number;
  applyTokens: number;
  cursorFromMs: number;
  cursorToMs: number;
  snapshot: string | null;
  error?: string;
}

export interface DreamDeps {
  home: string;
  provider: ChatProvider;
  config: DreamConfig;
  runDb: RunDb;
  recordUsage: (
    kind: string,
    runId: string,
    usage: { promptTokens?: number; completionTokens?: number; cacheHitTokens?: number },
  ) => void;
  feed?: Pick<Feed, "publish">;
}

interface ApplyOutcome {
  applied: string[];
  skipped: Array<{ note: string; why: string }>;
}

/** 一次完整做梦周期：收集 → 逐块计划+校验 → 执行 → 游标推进 → 报告落盘 */
export async function runDreamCycle(deps: DreamDeps): Promise<DreamReport> {
  const { home, provider, config, runDb, recordUsage, feed } = deps;
  const startedAtMs = Date.now();
  const stamp = snapshotStamp(startedAtMs);
  const cycleId = `dream-${stamp}`;
  const report: DreamReport = {
    startedAtMs, finishedAtMs: 0, cycleId,
    chunksProcessed: 0, backlogChunks: 0,
    corrected: 0, added: 0, archived: 0, unresolved: 0,
    unresolvedQuestions: [],
    droppedByEvidence: 0, invalidPlans: 0,
    applied: [], skipped: [],
    planTokens: 0, applyTokens: 0,
    cursorFromMs: 0, cursorToMs: 0,
    snapshot: null,
  };

  const state = readDreamState(home);
  report.cursorFromMs = state.cursorTsMs;
  const rows = collectDreamRows(home, state.cursorTsMs);
  const allChunks = chunkRows(rows);
  report.backlogChunks = allChunks.length;
  const chunks = allChunks.slice(0, Math.max(1, config.maxChunks));
  if (chunks.length === 0) {
    report.finishedAtMs = Date.now();
    return report; // 无积压：静默返回（无报告文件、游标不动）
  }

  // runs 表：计划/执行两行（source="dream"；失败也落行可见）
  const planRunId = `${cycleId}-plan`;
  const applyRunId = `${cycleId}-apply`;
  runDb.upsertRun({ id: planRunId, source: "dream", text: "做梦·记忆整备（计划）", status: "running",
    createdAtMs: startedAtMs, finishedAtMs: null, reply: null, error: null });
  runDb.upsertRun({ id: applyRunId, source: "dream", text: "做梦·记忆整备（执行）", status: "running",
    createdAtMs: startedAtMs, finishedAtMs: null, reply: null, error: null });

  const emit = (runId: string): ((e: RunEvent) => void) => (e: RunEvent) => {
    feed?.publish(e.type, runId, e.data);
  };

  const systemPrompt = await buildSystemPrompt({ home });
  const merged = emptyPlan();
  try {
    // ---- 计划阶段（只读，≤4 轮/块）----
    const planTools = [createFsTool(home, { readOnly: true }), createGrepTool(home)];
    for (const chunk of chunks) {
      const loop = new AgentLoop(provider, planTools, {
        maxTurns: 4,
        spillDir: path.join(home, "spill"),
        onEvent: emit(planRunId),
      });
      const outcome = await loop.run(
        [],
        planUserText(PLAN_PROMPT, chunk.text, chunk.startTsMs, chunk.endTsMs),
        planRunId,
        undefined,
        systemPrompt, // MEMORY.md 索引在系统提示（计划提示词的读取前提）
      );
      recordUsage("dream-plan", planRunId, outcome.usage);
      report.planTokens += outcome.usage.promptTokens + outcome.usage.completionTokens;
      const raw = extractJsonBlock(outcome.reply);
      if (!raw) {
        report.invalidPlans++;
        continue; // 垃圾输出：本块不执行（不写任何文件）
      }
      const { plan, dropped } = validatePlan(raw, chunk.text);
      report.droppedByEvidence += dropped;
      merged.corrected.push(...plan.corrected);
      merged.added.push(...plan.added);
      merged.archived.push(...plan.archived);
      merged.unresolved.push(...plan.unresolved);
    }
    report.corrected = merged.corrected.length;
    report.added = merged.added.length;
    report.archived = merged.archived.length;
    report.unresolved = merged.unresolved.length;
    report.unresolvedQuestions = merged.unresolved.map((u) => u.question).slice(0, 50);

    // ---- 执行阶段（只写 memory/，≤10 轮；计划为空则跳过）----
    if (isNonEmpty(merged)) {
      report.snapshot = snapshotMemory(home, Date.now());
      const applyLoop = new AgentLoop(
        provider,
        [createFsTool(home, { writeRoots: ["memory"] }), createGrepTool(home)],
        { maxTurns: 10, spillDir: path.join(home, "spill"), onEvent: emit(applyRunId) },
      );
      const outcome = await applyLoop.run(
        [],
        applyUserText(APPLY_PROMPT, JSON.stringify(merged, null, 2)),
        applyRunId,
        undefined,
        systemPrompt,
      );
      recordUsage("dream-apply", applyRunId, outcome.usage);
      report.applyTokens += outcome.usage.promptTokens + outcome.usage.completionTokens;
      const parsed = extractJsonBlock(outcome.reply) as Partial<ApplyOutcome> | null;
      if (parsed && Array.isArray(parsed.applied)) {
        report.applied = parsed.applied.map(String).slice(0, 100);
        report.skipped = Array.isArray(parsed.skipped)
          ? parsed.skipped
              .filter((s): s is { note: string; why: string } =>
                Boolean(s) && typeof s === "object" && typeof (s as { note?: unknown }).note === "string")
              .map((s) => ({ note: String(s.note), why: String((s as { why?: unknown }).why ?? "") }))
              .slice(0, 100)
          : [];
      }
    }

    // ---- 游标推进：积压未消化完 → 推进到已处理块边界（下晚接着整备，
    // 10 分钟重叠回看兜住切块边界）；全部消化完 → 推进到收集时刻（重叠窗
    // 只兜「读时在飞、写后落盘」的滞后行，不再整晚重喂同一批行）----
    const newCursor =
      chunks.length < allChunks.length ? chunks[chunks.length - 1].endTsMs : startedAtMs;
    writeDreamState(home, { ...state, cursorTsMs: newCursor });
    report.cursorToMs = newCursor;
    report.chunksProcessed = chunks.length;
    runDb.upsertRun({ id: planRunId, source: "dream", text: "做梦·记忆整备（计划）", status: "done",
      createdAtMs: startedAtMs, finishedAtMs: Date.now(),
      reply: `corrected ${report.corrected}/added ${report.added}/archived ${report.archived}/unresolved ${report.unresolved}`,
      error: null });
    runDb.upsertRun({ id: applyRunId, source: "dream", text: "做梦·记忆整备（执行）",
      status: "done",
      createdAtMs: startedAtMs, finishedAtMs: Date.now(),
      reply: report.applied.join("；").slice(0, 2000) || "（计划为空，未执行）", error: null });
  } catch (err) {
    // 中途失败：游标不推进（下次夜整备同窗重试），runs 行落 failed
    report.error = String(err).slice(0, 1000);
    report.finishedAtMs = Date.now();
    runDb.upsertRun({ id: planRunId, source: "dream", text: "做梦·记忆整备（计划）", status: "failed",
      createdAtMs: startedAtMs, finishedAtMs: Date.now(), reply: null, error: report.error });
    runDb.upsertRun({ id: applyRunId, source: "dream", text: "做梦·记忆整备（执行）", status: "failed",
      createdAtMs: startedAtMs, finishedAtMs: Date.now(), reply: null, error: report.error });
    writeReport(home, report);
    return report;
  }

  // ---- 报告落盘 + 托盘通知（corrected/unresolved 非空才发，否则静默）----
  report.finishedAtMs = Date.now();
  writeReport(home, report);
  if (report.corrected > 0 || report.unresolved > 0) {
    try {
      const lines = [
        `昨晚记忆整备（${report.cycleId}）：处理 ${report.chunksProcessed} 块转录。`,
        report.corrected > 0 ? `纠正记忆 ${report.corrected} 条。` : "",
        report.unresolved > 0 ? `有 ${report.unresolved} 件事需要你拍板（详见报告）。` : "",
        `报告：dream/reports/（网页「上下文管理 → 记忆整备」可看）。`,
        report.snapshot ? `快照：dream/snapshots/${report.snapshot}/（如需回滚整目录拷回 memory/）。` : "",
      ].filter(Boolean);
      const name = writeOutboxNotice(home, "做梦报告", cycleId, lines.join("\n"));
      feed?.publish("outbox-reply", cycleId, { file: name });
    } catch (err) {
      console.error(`gah dream: 报告通知落盘失败：${String(err)}`);
    }
  }
  return report;
}

/** 报告落盘：dream/reports/<时刻>.json + .md（人读摘要） */
export function writeReport(home: string, report: DreamReport): void {
  const dir = path.join(home, "dream", "reports");
  mkdirSync(dir, { recursive: true });
  writeFileSync(path.join(dir, `${report.cycleId}.json`), JSON.stringify(report, null, 2) + "\n", "utf8");
  const md = [
    `# 做梦报告（${report.cycleId}）`,
    "",
    `- 处理块数：${report.chunksProcessed}（积压 ${report.backlogChunks} 块，本轮消化到 ${report.chunksProcessed}）`,
    `- 纠正 ${report.corrected} ｜ 新增 ${report.added} ｜ 归档 ${report.archived} ｜ 悬而未决 ${report.unresolved}`,
    `- 证据校验丢弃 ${report.droppedByEvidence} 条 ｜ 无效计划 ${report.invalidPlans} 块`,
    `- 实际改动：${report.applied.length} 项` +
      (report.applied.length > 0 ? `\n  - ${report.applied.slice(0, 20).join("\n  - ")}` : ""),
    `- 用量：计划 ${report.planTokens} tok ｜ 执行 ${report.applyTokens} tok`,
    report.snapshot ? `- 快照：dream/snapshots/${report.snapshot}/（回滚 = 整目录拷回 memory/）` : "- 快照：无（本轮无需执行）",
    report.error ? `- ⚠️ 中途失败：${report.error}` : "",
    "",
    report.unresolvedQuestions.length > 0
      ? "## 悬而未决（需要你拍板）\n" + report.unresolvedQuestions.map((q) => `- ${q}`).join("\n")
      : "",
  ].filter((l) => l !== "").join("\n") + "\n";
  writeFileSync(path.join(dir, `${report.cycleId}.md`), md, "utf8");
}

/** 最近的报告文件名（网页状态卡用） */
export function latestReportFile(home: string): string | null {
  const dir = path.join(home, "dream", "reports");
  if (!existsSync(dir)) return null;
  const files = readdirSync(dir).filter((f) => f.endsWith(".json")).sort();
  return files.at(-1) ?? null;
}

/** 读报告 JSON（网关 /dream/report 消费；safeName 由网关先过） */
export function readReportFile(home: string, file: string): DreamReport | null {
  try {
    return JSON.parse(readFileSync(path.join(home, "dream", "reports", file), "utf8")) as DreamReport;
  } catch {
    return null;
  }
}
