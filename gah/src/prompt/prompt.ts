// ============================================================
// 提示词装配（蓝图 §3 src/prompt）：M0 = 人格 + AGENTS.md（家目录发现，
// 语义对齐 DSH cwd 发现）+ MEMORY.md 前 200 行注入（五层装配的 ①+②，
// §2.5）；技能摘要与主题记忆 JIT 属 M1。
// ============================================================

import { promises as fs } from "node:fs";
import path from "node:path";
import type { SkillSummary } from "../skills/loader.ts";
import { buildWorkspaceL0PromptSection } from "../memory/workspace.ts";

const AGENTS_CAP_BYTES = 32 * 1024;
const MEMORY_LINES = 200; // 官方预算：MEMORY.md 前 200 行自动注入（always-on 计划 §3.4）

/**
 * 按字节截断到 capBytes 内且不切出半个 UTF-8 字符（口径修正=对齐保存侧
 * Buffer.byteLength：AGENTS.md 的「32KB」按 UTF-8 字节计——纯 CJK 档按
 * UTF-16 码元数判定会放行约 3 倍字节进提示词）。未超限原样返回。
 * admin/contextAdmin 读侧共用本助手，保证两处口径一致。
 */
export function truncateUtf8Bytes(text: string, capBytes: number): string {
  const buf = Buffer.from(text, "utf8");
  if (buf.length <= capBytes) return text;
  let end = capBytes;
  while (end > 0 && (buf[end] & 0xc0) === 0x80) end--; // 退到字符边界（续字节 10xxxxxx）
  return buf.subarray(0, end).toString("utf8");
}

export const DEFAULT_PERSONA =
  "你是 GoodyBox 管家——一台 Windows 工具箱应用里的 always-on 个人智能体。" +
  "你被事件唤醒工作，一次只处理交给你的事；回复用简体中文，简洁、直接、只说有用的。" +
  "fs/grep/shell 覆盖工作区与 GoodyBox 数据目录（软件数据文件可直接修改；" +
  "软件运行文件与数据目录之外的外部操作，先向用户请示）；%GOODYBOX_CLI% 内置命令行负责" +
  "结构化域操作（工具清单见 `\"%GOODYBOX_CLI%\" tools`，写类操作直接生效；shell 是 cmd /c——" +
  "JSON 参数用双引号包裹、内部引号 \\\" 一层转义，禁止单引号与多层转义）。" +
  "每轮先读 MEMORY.md 索引，持久状态随手写进 memory/ 文件。" +
  "需要用户知道的事，写进工作区 outbox/ 目录（一事一文件）；其余安静做事。";

export interface PromptContext {
  home: string; // GAH 家目录（AGENTS.md / memory/MEMORY.md 发现根）
  persona?: string;
  /** 技能摘要（稳定前缀①层；正文 JIT 经 fs 读取） */
  skills?: SkillSummary[];
  /** 测试注入：读文件替身 */
  readFile?: (p: string) => Promise<string>;
}

const WEEKDAYS = ["日", "一", "二", "三", "四", "五", "六"];

export function currentTimeLine(now: Date): string {
  const pad = (n: number) => String(n).padStart(2, "0");
  const date = `${now.getFullYear()}-${pad(now.getMonth() + 1)}-${pad(now.getDate())}`;
  return (
    `当前时间：${date}（星期${WEEKDAYS[now.getDay()]}）` +
    `${pad(now.getHours())}:${pad(now.getMinutes())}。涉及「今天/明天/日期」一律以此为准。`
  );
}

/**
 * 时钟注入（T-127 批 1-3，P-108 权威时钟保留）：从 system 提示挪到用户
 * 消息尾部。system 是请求前缀的起点，分钟一变整段前缀的缓存作废——
 * system 保持字节级稳定（跨 run 公共前缀尽量长），时刻随本次任务正文走。
 * 权威时钟仍在（P-108：日期绝不让模型猜），只是换了位置。
 */
export function withClock(text: string, now: Date): string {
  return `${text}\n\n${currentTimeLine(now)}`;
}

export async function buildSystemPrompt(ctx: PromptContext): Promise<string> {
  const read = ctx.readFile ?? ((p: string) => fs.readFile(p, "utf8"));
  const parts: string[] = [ctx.persona ?? DEFAULT_PERSONA];

  if (ctx.skills && ctx.skills.length > 0) {
    const lines = ctx.skills.map((s) => `- ${s.name}：${s.description}（正文 skills/${s.hint}）`);
    parts.push(`# 技能摘要（正文按需读取）\n\n${lines.join("\n")}`);
  }

  const agentsPath = path.join(ctx.home, "AGENTS.md");
  try {
    const raw = await read(agentsPath);
    const capped = truncateUtf8Bytes(raw, AGENTS_CAP_BYTES);
    const text = capped === raw ? raw : capped + "\n…[已截断]";
    parts.push(`# 工作区指令（AGENTS.md）\n\n${text}`);
  } catch {
    // 无 AGENTS.md = 无追加指令
  }

  const memoryPath = path.join(ctx.home, "memory", "MEMORY.md");
  try {
    const raw = await read(memoryPath);
    const lines = raw.split("\n").slice(0, MEMORY_LINES).join("\n");
    parts.push(`# 记忆索引（MEMORY.md 前 ${MEMORY_LINES} 行，每轮刷新注入）\n\n${lines}`);
  } catch {
    // 无记忆文件 = 冷启动
  }

  // L0 渐进式个人工作区导览（仅真实文件系统路径触发，单测 mock readFile 零干扰）
  if (!ctx.readFile) {
    try {
      const wsL0 = buildWorkspaceL0PromptSection(ctx.home);
      if (wsL0) parts.push(wsL0);
    } catch {
      // 工作区导览失败不影响正常对话
    }
  }

  return parts.join("\n\n");
}
