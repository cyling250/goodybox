// ============================================================
// admin/mcpAdmin：MCP 管理面（T-120 重做：内置模块卡片 + 用户自定义
// server CRUD）。清单装饰、工具逐项开关、内置模块启停、用户 server
// 增删——全部热生效（对账 hub → 重建工具面）；配置落盘经 main 装配
// 注入的 persistConfig（provider/mcp 两节共用）。
// 批 6 自 main.ts 按域拆出（行为等价，基准 = 既有全部用例）；
// 闭包状态变成员，依赖经 main 装配显式注入（admin/* 互不引用）。
// ============================================================

import { existsSync } from "node:fs";
import path from "node:path";
import { spawn } from "node:child_process";
import type { McpHub, McpServerSpec } from "../mcp/client.ts";
import { MCP_MODULES, normalizeToolName } from "../mcp/modules.ts";
import type { GahConfig } from "../config/config.ts";

export interface McpAdminDeps {
  /** MCP server 统一拉起/对账（main 装配持有） */
  mcpHub: McpHub;
  /** GAH 配置对象（mcp.servers / mcp.builtin 就地变更，main 同源可见） */
  config: GahConfig;
  /** 内置围栏工具名（运行时面板 T-114，main 装配传入） */
  builtinToolNames: string[];
  /** web 开关状态存取（admin/webstate.ts 的结构镜像；经 main 装配注入，
   * admin 间不互引） */
  webState: {
    read(): { disabledSkills: string[]; disabledTools: string[] };
    write(state: { disabledSkills: string[]; disabledTools: string[] }): boolean;
  };
  /** MCP spec 现算（内置+用户自定义；spec 编排留在 main 装配层） */
  getSpecs: () => McpServerSpec[];
  /** 工具面热重建（main 装配：loop.setTools(allTools())） */
  rebuildTools: () => void;
  home: string;
  /** 技能根目录（openDir 的 skills 分支用） */
  skillsRoot: string;
  /** config.json 持久化（main 装配注入） */
  persistConfig: () => boolean;
}

export function createMcpAdmin(deps: McpAdminDeps): {
  mcpList(): Record<string, unknown>;
  setToolEnabled(name: string, enabled: boolean): boolean;
  applyMcpSpecs(): Promise<boolean>;
  mcpModuleSet(id: string, enabled: boolean): Promise<{ ok: boolean }>;
  mcpServerUpsert(
    name: string,
    data: Record<string, unknown>,
  ): Promise<{ ok: boolean; error?: string }>;
  mcpServerDelete(name: string): Promise<{ ok: boolean }>;
  openDir(kind: string, name?: string): { ok: boolean };
} {
  const { mcpHub, config, builtinToolNames, webState, getSpecs, rebuildTools } = deps;
  // ---- MCP 管理面（T-120 重做：内置模块卡片 + 用户自定义 server CRUD）----
  const mcpList = () => {
    const st = webState.read();
    const decorate = (entry: ReturnType<McpHub["snapshot"]>[number]) => ({
      key: entry.key,
      kind: entry.kind,
      title: entry.title,
      command: entry.command,
      enabled: entry.enabled,
      status: entry.status,
      error: entry.error,
      tools: entry.tools.map((t) => {
        const name = normalizeToolName(t.name);
        return { name, description: t.description, enabled: !st.disabledTools.includes(name) };
      }),
    });
    const snap = mcpHub.snapshot();
    return {
      modules: snap.filter((s) => s.kind === "builtin").map(decorate),
      servers: snap.filter((s) => s.kind === "user").map(decorate),
      builtinTools: builtinToolNames,
    };
  };
  const knownMcpToolNames = (): string[] =>
    mcpHub.snapshot().flatMap((s) => s.tools.map((t) => normalizeToolName(t.name)));
  const setToolEnabled = (name: string, enabled: boolean): boolean => {
    const key = normalizeToolName(name);
    if (!knownMcpToolNames().includes(key)) return false;
    const st = webState.read();
    const next = st.disabledTools.filter((n) => n !== key);
    if (!enabled) next.push(key);
    return webState.write({ ...st, disabledTools: next });
  };
  /** MCP 形态变更后统一收口：对账 hub → 重建工具面（热生效，免侧车重启） */
  const applyMcpSpecs = async (): Promise<boolean> => {
    try {
      await mcpHub.reconcile(getSpecs());
      rebuildTools();
      return true;
    } catch {
      return false;
    }
  };
  const upsertUserServer = (
    name: string,
    data: { command?: unknown; args?: unknown; env?: unknown; enabled?: unknown },
  ): { ok: boolean; error?: string } => {
    const key = (name ?? "").trim();
    const command = typeof data.command === "string" ? data.command.trim() : "";
    if (!key || /[\\/:*?"<>|]/.test(key)) return { ok: false, error: "名称必填且不得含路径分隔符" };
    if (!command) return { ok: false, error: "command 必填（stdio 启动命令）" };
    const args = Array.isArray(data.args) ? (data.args as unknown[]).filter((a): a is string => typeof a === "string" && a.trim() !== "") : undefined;
    let env: Record<string, string> | undefined;
    if (data.env && typeof data.env === "object") {
      env = {};
      for (const [k, v] of Object.entries(data.env as Record<string, unknown>)) {
        if (typeof k === "string" && k && typeof v === "string") env[k] = v;
      }
      if (Object.keys(env).length === 0) env = undefined;
    }
    const servers = { ...(config.mcp.servers ?? {}) };
    servers[key] = {
      command,
      ...(args && args.length > 0 ? { args } : {}),
      ...(env ? { env } : {}),
      enabled: data.enabled !== false,
    };
    config.mcp.servers = servers;
    return { ok: true };
  };
  const deleteUserServer = (name: string): { ok: boolean } => {
    const servers = { ...(config.mcp.servers ?? {}) };
    if (!servers[name]) return { ok: false };
    delete servers[name];
    config.mcp.servers = servers;
    return { ok: true };
  };
  // 内置模块启停（热生效）
  const mcpModuleSet = async (id: string, enabled: boolean): Promise<{ ok: boolean }> => {
    if (!MCP_MODULES.some((m) => m.id === id)) return { ok: false };
    const builtin = { ...(config.mcp.builtin ?? {}) };
    if (enabled) delete builtin[id]; // 缺省键 = 启用（配置面保持最小）
    else builtin[id] = { enabled: false };
    config.mcp.builtin = builtin;
    if (!deps.persistConfig()) return { ok: false };
    return { ok: await applyMcpSpecs() };
  };
  // 用户自定义 server 增改（热生效；name 为键）
  const mcpServerUpsert = async (
    name: string,
    data: Record<string, unknown>,
  ): Promise<{ ok: boolean; error?: string }> => {
    const res = upsertUserServer(name, data);
    if (!res.ok) return res;
    if (!deps.persistConfig()) return { ok: false, error: "config.json 写盘失败" };
    const applied = await applyMcpSpecs();
    return applied ? { ok: true } : { ok: false, error: "server 启动失败（配置已保存）" };
  };
  const mcpServerDelete = async (name: string): Promise<{ ok: boolean }> => {
    if (!deleteUserServer(name).ok) return { ok: false };
    if (!deps.persistConfig()) return { ok: false };
    return { ok: await applyMcpSpecs() };
  };
  // 打开文件夹（T-116 技能页 / T-120 用户自定义 MCP）：explorer 起独立进程
  const openDir = (kind: string, name?: string): { ok: boolean } => {
    let dir: string | null = null;
    if (kind === "skills") dir = deps.skillsRoot;
    else if (kind === "home") dir = deps.home;
    else if (kind === "mcp-user") {
      const server = name ? config.mcp.servers?.[name] : undefined;
      if (!server) return { ok: false };
      // 命令带路径分隔符 → 其所在目录；裸命令名（PATH 上）→ GAH 家目录
      if (server.command.includes("/") || server.command.includes("\\")) {
        dir = path.dirname(server.command);
      } else {
        dir = deps.home;
      }
    }
    if (!dir || !existsSync(dir)) return { ok: false };
    try {
      const child = spawn("explorer.exe", [dir], { detached: true, stdio: "ignore" });
      child.unref();
      return { ok: true };
    } catch {
      return { ok: false };
    }
  };
  return {
    mcpList,
    setToolEnabled,
    applyMcpSpecs,
    mcpModuleSet,
    mcpServerUpsert,
    mcpServerDelete,
    openDir,
  };
}
