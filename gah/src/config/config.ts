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
  /** API Key 直存（T-120 智能体设置页成为唯一编辑口；env 缺失时兜底。
   *  本机单用户文件，与 GoodyBox.ini 旧档同保密级） */
  apiKey?: string;
  contextTokens: number;
  /** 思考强度（T-116）：off/low/medium/high——逐商映射见 provider.applyThinking */
  thinking?: ThinkingLevel;
  /** 可选后台省钱模型（定时任务/做梦/自动晨报优先使用；留空则与主模型一致） */
  backgroundModel?: string;
}

/** 用户自定义 MCP server（T-120：多 server 管理，网页增删改查） */
export interface McpUserServer {
  /** stdio 启动命令（绝对路径或 PATH 上的命令名） */
  command: string;
  args?: string[];
  /** 额外环境变量（机密经此注入，不进日志） */
  env?: Record<string, string>;
  /** 关=不拉起、工具不进工具面（缺省 true） */
  enabled?: boolean;
}

export interface McpConfig {
  /** @deprecated 内置九模块 server 已删除（goodybox-cli.exe 直调口径），此键不再读取；
   *  旧档残留原样保留、不回写新值 */
  dir?: string;
  /** 用户自定义 server（键 = 显示名；网页增删改查，热生效） */
  servers?: Record<string, McpUserServer>;
  /** @deprecated T-120 前的单 server 配置：加载时迁移为 servers.custom，仅读不写 */
  command?: string;
  args?: string[];
}

/** 估价价表覆盖（批 3；缺省同 usage/cost.ts DEFAULT_PRICES，元/百万 token） */
export interface PricingConfig {
  inputMiss?: number;
  inputHit?: number;
  output?: number;
  peakMultiplier?: number;
}

/** 日预算（批 3）：dailyCny 缺省 2，0=关；只拦定时类 run（usage/budget.ts） */
export interface BudgetConfig {
  dailyCny?: number;
}

/** 做梦（批 4）：夜间离线记忆整备。enabled 默认 false——先网页手动验收、
 *  看过报告无误后再改 config.json 开夜间 CRON（上线步骤①②③） */
export interface DreamSettings {
  enabled?: boolean;
  cron?: string;
  maxChunks?: number;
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
  /** 估价价表（批 3）：换商只改这里 */
  pricing?: PricingConfig;
  /** 日预算熔断（批 3）：dailyCny 缺省 2，0=关 */
  budget?: BudgetConfig;
  /** 做梦（批 4）：夜间记忆整备调度 */
  dream?: DreamSettings;
}

function defaultConfig(): GahConfig {
  const preset = PROVIDER_PRESETS[DEFAULT_PRESET_ID];
  return {
    gatewayPort: 0,
    maxTurns: 32, // T-147：16 对三件套这类批量任务不够（空转烧满即 LoopError），加倍留余量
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
  const file = path.join(home, "config.json");
  let raw: string;
  try {
    raw = await fs.readFile(file, "utf8");
  } catch {
    return config; // 无配置文件 = 全默认
  }
  let overrides: Partial<GahConfig>;
  try {
    overrides = JSON.parse(raw) as Partial<GahConfig>;
  } catch (err) {
    // 坏档兜底（与 session/inbox/tasks「坏档跳过」口径一致）：config.json 写半截
    // 或手改坏掉时回全默认继续起服，不再让 main fatal——日志带路径与简讯供排查。
    // R5-03：回默认前先把坏档改名 .bad 留证（TodoProposal/CalendarTaskStore 的
    // .bad 纪律同款）——否则后续 persistConfig / C++ migrateProviderFromIni 写回
    // 会把 provider 节（API Key）无证覆盖。Node rename 默认覆盖同名旧 .bad，
    // 只留最近一份证据；改名失败不阻断启动，坏档原地保留下次 load 再试。
    try {
      await fs.rename(file, `${file}.bad`);
      console.error(
        `gah config: config.json 解析失败，坏档已改名 config.json.bad 留证，已回默认配置：` +
          `${file}（${String(err).slice(0, 200)}）`,
      );
    } catch (renameErr) {
      console.error(
        `gah config: config.json 解析失败且改名 .bad 留证失败（坏档原地保留），已回默认配置：` +
          `${file}（parse: ${String(err).slice(0, 200)}；rename: ` +
          `${String(renameErr).slice(0, 200)}）`,
      );
    }
    return config;
  }
  if (typeof overrides.gatewayPort === "number") config.gatewayPort = overrides.gatewayPort;
  if (typeof overrides.maxTurns === "number") config.maxTurns = overrides.maxTurns;
  if (typeof overrides.turnTimeoutMs === "number") config.turnTimeoutMs = overrides.turnTimeoutMs;
  if (overrides.provider) {
    // provider 级浅合并：给什么补什么，预设兜底
    Object.assign(config.provider, overrides.provider);
  }
  if (overrides.mcp) {
    // 去 builtin：旧档 mcp.builtin 键加载即丢弃（内置九模块 server 删除，
    // 域能力改由桌面注入的 goodybox-cli.exe 经 shell 工具直调）——不进内存
    // 配置，后续 persistConfig 也不会把该键回写盘上（无 builtin 键 = 正常态）
    const rawMcp = overrides.mcp as Record<string, unknown>;
    delete rawMcp.builtin;
    Object.assign(config.mcp, rawMcp);
  }
  if (typeof overrides.skillsRoot === "string") config.skillsRoot = overrides.skillsRoot;
  if (typeof overrides.chatIdleMinutes === "number") config.chatIdleMinutes = overrides.chatIdleMinutes;
  if (overrides.pricing && typeof overrides.pricing === "object") {
    config.pricing = { ...overrides.pricing };
  }
  if (overrides.budget && typeof overrides.budget === "object") {
    config.budget = { ...overrides.budget };
  }
  if (overrides.dream && typeof overrides.dream === "object") {
    config.dream = { ...overrides.dream };
  }
  // T-120 迁移：T-120 前的单 server 配置 {command,args} → servers.custom
  //（只读不写回，下次保存 provider/MCP 时自然落成新结构）
  if (config.mcp.command && (!config.mcp.servers || Object.keys(config.mcp.servers).length === 0)) {
    config.mcp.servers = {
      custom: { command: config.mcp.command, args: config.mcp.args, enabled: true },
    };
  }
  return config;
}
