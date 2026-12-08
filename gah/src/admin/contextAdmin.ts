// ============================================================
// admin/contextAdmin：七栏目管理面提供方（T-115）的本地内容资产域——
// 上下文管理（会话消息/记忆/spill 文件清单与删除、注入）、技能
// （清单/SKILL.md 全文/逐项开关/重扫）、个性化提示词（AGENTS.md
// 双层读写，32KB 截断同装配口径）。
// 批 6 自 main.ts 按域拆出（行为等价，基准 = 既有全部用例）；
// 闭包状态变成员，依赖经 main 装配显式注入（admin/* 互不引用）。
// safeName 收敛（批 5 登记待办）：文件名白名单统一 import 批 5 加固版
//（gateway/server.ts 导出）——唯一有意收紧：`C:x`/`con` 类 key 由放行
// 变拒绝；`/ \ ..` 既有拒绝不变。
// ============================================================

import { readdirSync, readFileSync, statSync, unlinkSync, writeFileSync } from "node:fs";
import path from "node:path";
import { safeName } from "../gateway/server.ts";
import type { JsonlSession } from "../session/store.ts";
import type { SkillSummary } from "../skills/loader.ts";
import { loadSkills } from "../skills/loader.ts";
import { DEFAULT_PERSONA, truncateUtf8Bytes } from "../prompt/prompt.ts";

/** 最近一轮真实用量（运行时面板 T-114；main 闭包成员，经 getter 注入） */
export interface RuntimeUsage {
  runId: string;
  promptTokens: number;
  completionTokens: number;
  tsMs: number;
}

/** web 开关状态存取（admin/webstate.ts 的结构镜像；经 main 装配注入） */
export interface WebStateAccess {
  read(): { disabledSkills: string[]; disabledTools: string[] };
  write(state: { disabledSkills: string[]; disabledTools: string[] }): boolean;
}

export interface ContextAdminDeps {
  home: string;
  /** 工作会话（对话集，视图一）；删除/注入直接落账 */
  session: JsonlSession;
  /** 技能根目录（启动时定盘：config.skillsRoot ?? home/skills） */
  skillsRoot: string;
  /** 启动时已装载的技能清单（重扫由 refreshSkills 就地替换） */
  initialSkills: SkillSummary[];
  /** 上下文窗口 token 上限（providerSet 可热改，经 main 现读） */
  windowTokens: () => number;
  /** 运行时面板状态（最近一轮用量与压缩次数，main 维护） */
  runtimeStats: () => { last: RuntimeUsage | null; compactions: number };
  /** web 开关状态存取（main 装配注入） */
  webState: WebStateAccess;
}

export function createContextAdmin(deps: ContextAdminDeps): {
  contextList(): Record<string, unknown>;
  contextDelete(kind: string, key: string): { deleted: boolean };
  contextInject(text: string): { injected: boolean };
  skillsList(): Record<string, unknown>;
  skillContent(name: string): { content: string };
  setSkillEnabled(name: string, enabled: boolean): boolean;
  refreshSkills(): Promise<Record<string, unknown>>;
  /** 提示词装配取用（main 的 runWakeItem/runChat 每轮调用） */
  enabledSkills(): SkillSummary[];
  promptGet(): Record<string, unknown>;
  promptSave(text: string): { saved: boolean; bytes: number };
} {
  const { home, session, skillsRoot, webState } = deps;
  let skills = deps.initialSkills;

  // ---- 个性化提示词（双层：persona 固定层只读 + AGENTS.md 个性化层可写，
  //——Always-on 不等于隐藏；AGENTS.md 每次现读（32KB 截断同装配口径）。
  const AGENTS_CAP_BYTES = 32 * 1024;
  const readAgentsMd = (): string => {
    try {
      const raw = readFileSync(path.join(home, "AGENTS.md"), "utf8");
      // 截断口径=保存侧：按 UTF-8 字节（Buffer.byteLength）判定并切片，
      // 不切出半个字符（truncateUtf8Bytes；纯 CJK 档按码元数会放行 ~3 倍字节）
      const capped = truncateUtf8Bytes(raw, AGENTS_CAP_BYTES);
      return capped === raw ? raw : capped + "\n…[已截断]";
    } catch {
      return ""; // 无 AGENTS.md = 无个性化指令
    }
  };
  const listDirFiles = (dir: string): Array<{ name: string; bytes: number }> => {
    try {
      return readdirSync(dir, { withFileTypes: true })
        .filter((e) => e.isFile())
        .map((e) => ({ name: e.name, bytes: statSync(path.join(dir, e.name)).size }));
    } catch {
      return [];
    }
  };
  const contextList = () => {
    const messages = session.messages().map((m, i) => ({
      index: i,
      role: m.role,
      content: typeof m.content === "string" ? m.content.slice(0, 600) : "",
      toolCalls: (m.tool_calls ?? []).map((c) => c.function.name),
    }));
    const stats = deps.runtimeStats();
    return {
      stats: {
        windowTokens: deps.windowTokens(),
        last: stats.last,
        sessionMessages: messages.length,
        compactions: stats.compactions,
      },
      messages,
      memoryFiles: listDirFiles(path.join(home, "memory")),
      spillFiles: listDirFiles(path.join(home, "spill")),
    };
  };
  const contextDelete = (kind: string, key: string): { deleted: boolean } => {
    if (kind === "message") {
      const index = Number(key);
      const messages = session.messages();
      if (!Number.isInteger(index) || index < 0 || index >= messages.length) return { deleted: false };
      messages.splice(index, 1);
      // 复用压缩基线机制落账（追加式审计；tool 配对由 loop 装配净化兜底）；
      // 磁盘异常只留痕不外逸——无 catch 的 reject 会成 unhandled rejection 崩进程
      session.appendCompacted(messages).catch((err) =>
        console.error(`gah context: 删除消息落账失败：${String(err)}`),
      );
      return { deleted: true };
    }
    const name = safeName(key);
    if (!name) return { deleted: false };
    const dir = kind === "memory" ? path.join(home, "memory") : kind === "spill" ? path.join(home, "spill") : null;
    if (!dir) return { deleted: false };
    try {
      unlinkSync(path.join(dir, name));
      return { deleted: true };
    } catch {
      return { deleted: false };
    }
  };
  const contextInject = (text: string): { injected: boolean } => {
    const trimmed = text.trim();
    if (!trimmed || Buffer.byteLength(trimmed, "utf8") > 64 * 1024) return { injected: false };
    // 同上：落账失败留痕，不崩进程（响应行为不变）
    session.appendMessage({ role: "user", content: trimmed }).catch((err) =>
      console.error(`gah context: 注入消息落账失败：${String(err)}`),
    );
    return { injected: true };
  };
  const skillContent = (name: string): { content: string } => {
    const base = safeName(name);
    if (!base) return { content: "" };
    try {
      const raw = readFileSync(path.join(skillsRoot, base, "SKILL.md"), "utf8");
      return { content: raw.length > 64 * 1024 ? raw.slice(0, 64 * 1024) + "\n…[已截断]" : raw };
    } catch {
      return { content: "" };
    }
  };
  const skillsList = () => {
    const st = webState.read();
    return {
      skillsRoot,
      skills: skills.map((s) => ({
        name: s.name,
        description: s.description,
        hint: s.hint,
        enabled: !st.disabledSkills.includes(s.name),
      })),
    };
  };
  const setSkillEnabled = (name: string, enabled: boolean): boolean => {
    if (!skills.some((s) => s.name === name)) return false;
    const st = webState.read();
    const next = st.disabledSkills.filter((n) => n !== name);
    if (!enabled) next.push(name);
    return webState.write({ ...st, disabledSkills: next });
  };
  /** 技能刷新（重扫 skills/ 目录，清单就地替换） */
  const refreshSkills = async (): Promise<Record<string, unknown>> => {
    skills = await loadSkills(skillsRoot);
    return skillsList();
  };
  const enabledSkills = (): SkillSummary[] => {
    const st = webState.read();
    return skills.filter((s) => !st.disabledSkills.includes(s.name));
  };
  const promptGet = () => ({ persona: DEFAULT_PERSONA, content: readAgentsMd() });
  const promptSave = (text: string): { saved: boolean; bytes: number } => {
    const bytes = Buffer.byteLength(text, "utf8");
    if (!text.trim() || bytes > AGENTS_CAP_BYTES) return { saved: false, bytes: 0 };
    try {
      writeFileSync(path.join(home, "AGENTS.md"), text, "utf8");
      return { saved: true, bytes };
    } catch {
      return { saved: false, bytes: 0 };
    }
  };
  return {
    contextList,
    contextDelete,
    contextInject,
    skillsList,
    skillContent,
    setSkillEnabled,
    refreshSkills,
    enabledSkills,
    promptGet,
    promptSave,
  };
}
