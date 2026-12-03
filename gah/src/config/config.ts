// ============================================================
// 配置：一个 JSON（蓝图 §3 src/config）。GAH 家目录 config.json 可选，
// 缺省全走 DeepSeek 预设；两级浅合并（provider 整体覆盖）。
// ============================================================

import { promises as fs } from "node:fs";
import path from "node:path";
import { DEFAULT_PRESET_ID, PROVIDER_PRESETS } from "../provider/presets.ts";
import type { ThinkingLevel } from "../provider/provider.ts";

export interface ProviderConfig {
  id: string;
  baseURL: string;
  model: string;
  apiKeyEnv: string;
  contextTokens: number;
  /** 思考强度（T-116）：off/low/medium/high——逐商映射见 provider.applyThinking */
  thinking?: ThinkingLevel;
}

export interface McpConfig {
  /** goodybox_mcp_server 绝对路径；缺省依次取 GAH_MCP_SERVER 环境变量、
   *  都没有则 MCP 不接入（仅内置工具），启动日志明示 */
  command?: string;
  args?: string[];
}

export interface GahConfig {
  /** 网关端口；0 = 临时端口（默认，免与 DSH 等冲突，地址走 stdout 捕获） */
  gatewayPort: number;
  maxTurns: number;
  turnTimeoutMs: number;
  provider: ProviderConfig;
  mcp: McpConfig;
  /** 技能根目录（SKILL.md 目录格式，兼容 DSH）；缺省=家目录 skills/ */
  skillsRoot?: string;
  /** 对话分集空闲分钟数（架构核对 A-1）：idle 超此值即归档上一集开新集 */
  chatIdleMinutes?: number;
}

function defaultConfig(): GahConfig {
  const preset = PROVIDER_PRESETS[DEFAULT_PRESET_ID];
  return {
    gatewayPort: 0,
    maxTurns: 16,
    turnTimeoutMs: 120_000,
    provider: {
      id: preset.id,
      baseURL: preset.baseURL,
      model: preset.model,
      apiKeyEnv: preset.apiKeyEnv,
      contextTokens: preset.contextTokens,
    },
    mcp: {},
  };
}

export async function loadConfig(home: string): Promise<GahConfig> {
  const config = defaultConfig();
  let raw: string;
  try {
    raw = await fs.readFile(path.join(home, "config.json"), "utf8");
  } catch {
    return config; // 无配置文件 = 全默认
  }
  const overrides = JSON.parse(raw) as Partial<GahConfig>;
  if (typeof overrides.gatewayPort === "number") config.gatewayPort = overrides.gatewayPort;
  if (typeof overrides.maxTurns === "number") config.maxTurns = overrides.maxTurns;
  if (typeof overrides.turnTimeoutMs === "number") config.turnTimeoutMs = overrides.turnTimeoutMs;
  if (overrides.provider) {
    // provider 级浅合并：给什么补什么，预设兜底
    Object.assign(config.provider, overrides.provider);
  }
  if (overrides.mcp) {
    Object.assign(config.mcp, overrides.mcp);
  }
  if (typeof overrides.skillsRoot === "string") config.skillsRoot = overrides.skillsRoot;
  if (typeof overrides.chatIdleMinutes === "number") config.chatIdleMinutes = overrides.chatIdleMinutes;
  return config;
}
