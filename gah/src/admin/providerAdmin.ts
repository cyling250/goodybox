// ============================================================
// admin/providerAdmin：模型 API（T-120 智能体设置页唯一编辑口）——
// 读现值 + 热更新（进程内重建，下一轮生效，免侧车重启）+ 持久化
// （config.json 经 main 装配注入的 persistConfig，provider/mcp 两节
// 共用）+ 测试连接（一次性 provider 发真实最小请求）+ 思考强度快捷口。
// 批 6 自 main.ts 按域拆出（行为等价，基准 = 既有全部用例）；
// 闭包状态变成员，依赖经 main 装配显式注入（admin/* 互不引用）。
// ============================================================

import { PROVIDER_PRESETS } from "../provider/presets.ts";
import { OpenAiCompatProvider } from "../provider/provider.ts";
import type { Usage } from "../provider/types.ts";
import type { GahConfig } from "../config/config.ts";

export interface ProviderAdminDeps {
  /** 兼容 OpenAI 的模型提供方（main 装配持有，热更新就地生效） */
  provider: OpenAiCompatProvider;
  /** GAH 配置对象（provider 节就地变更，main 同源可见） */
  config: GahConfig;
  /** config.json 持久化（main 装配注入） */
  persistConfig: () => boolean;
  /** 上下文上限热改回调（main 装配：compactor.setContextTokens） */
  setContextTokens: (n: number) => void;
  /** 测试连接用量记账（批 3 kind="test"；usage 为 null 不回调） */
  onTestUsage?: (usage: Usage) => void;
}

export function createProviderAdmin(deps: ProviderAdminDeps): {
  providerGet(): Record<string, unknown>;
  providerSet(patch: Record<string, unknown>): { ok: boolean; error?: string };
  providerTest(patch: Record<string, unknown>): Promise<{ ok: boolean; reply?: string; error?: string }>;
  modelConfigGet(): Record<string, unknown>;
  modelConfigSet(thinking: string): { ok: boolean };
} {
  const { provider, config, persistConfig, setContextTokens } = deps;
  // 模型 API（T-120 智能体设置页唯一编辑口）：读现值 + 热更新 + 持久化
  const providerGet = () => ({
    id: config.provider.id,
    baseURL: provider.getConfig().baseURL,
    apiKey: provider.getConfig().apiKey,
    apiKeyEnv: config.provider.apiKeyEnv,
    model: provider.getConfig().model,
    backgroundModel: config.provider.backgroundModel ?? "",
    thinking: provider.getThinking(),
    contextTokens: config.provider.contextTokens,
    presets: Object.values(PROVIDER_PRESETS).map((p) => ({
      id: p.id, label: p.label, baseURL: p.baseURL, model: p.model,
    })),
  });
  const providerSet = (
    patch: Record<string, unknown>,
  ): { ok: boolean; error?: string } => {
    const id = typeof patch.id === "string" && (PROVIDER_PRESETS[patch.id] || patch.id === "custom") ? patch.id : null;
    if (!id) return { ok: false, error: "预设 id 非法（deepseek/glm/openai/custom）" };
    const baseURL = typeof patch.baseURL === "string" ? patch.baseURL.trim() : "";
    if (!/^https?:\/\/.+/.test(baseURL)) return { ok: false, error: "Base URL 需为 http(s) 地址" };
    const model = typeof patch.model === "string" ? patch.model.trim() : "";
    if (!model) return { ok: false, error: "模型名必填" };
    if (typeof patch.apiKey !== "string") return { ok: false, error: "apiKey 必填（可为空串）" };
    const contextTokens = Number(patch.contextTokens);
    if (!Number.isFinite(contextTokens) || contextTokens < 4096 || contextTokens > 10_000_000)
      return { ok: false, error: "上下文上限需为 4096~10000000 的数值" };
    const thinking = typeof patch.thinking === "string" && ["off", "low", "medium", "high"].includes(patch.thinking)
      ? (patch.thinking as "off" | "low" | "medium" | "high")
      : provider.getThinking();
    const backgroundModel =
      typeof patch.backgroundModel === "string"
        ? patch.backgroundModel.trim()
        : (config.provider.backgroundModel ?? "");
    const apiKeyEnv = id === "custom" ? config.provider.apiKeyEnv : PROVIDER_PRESETS[id].apiKeyEnv;
    // 热应用（进程内重建，下一轮生效，免侧车重启）
    provider.updateConfig({ baseURL, apiKey: patch.apiKey, model, presetId: id });
    provider.setThinking(thinking);
    config.provider.id = id;
    config.provider.baseURL = baseURL;
    config.provider.model = model;
    config.provider.backgroundModel = backgroundModel || undefined;
    config.provider.apiKey = patch.apiKey;
    config.provider.apiKeyEnv = apiKeyEnv;
    config.provider.contextTokens = contextTokens;
    config.provider.thinking = thinking;
    setContextTokens(contextTokens);
    const persisted = persistConfig();
    return persisted ? { ok: true } : { ok: true, error: "已热生效，但 config.json 写盘失败（重启后回旧值）" };
  };
  // 测试连接：用表单现值起一次性 provider 发真实最小请求（20s 上限）
  const providerTest = async (
    patch: Record<string, unknown>,
  ): Promise<{ ok: boolean; reply?: string; error?: string }> => {
    const cur = provider.getConfig();
    const baseURL = typeof patch.baseURL === "string" && patch.baseURL.trim() ? patch.baseURL.trim() : cur.baseURL;
    const apiKey = typeof patch.apiKey === "string" ? patch.apiKey : cur.apiKey;
    const model = typeof patch.model === "string" && patch.model.trim() ? patch.model.trim() : cur.model;
    const id = typeof patch.id === "string" && (PROVIDER_PRESETS[patch.id] || patch.id === "custom") ? patch.id : cur.presetId || config.provider.id;
    const thinking =
      typeof patch.thinking === "string" && ["off", "low", "medium", "high"].includes(patch.thinking)
        ? (patch.thinking as "off" | "low" | "medium" | "high")
        : provider.getThinking();
    if (!/^https?:\/\/.+/.test(baseURL)) return { ok: false, error: "Base URL 非法" };
    if (!apiKey.trim()) return { ok: false, error: "API Key 为空" };
    if (!model) return { ok: false, error: "模型名为空" };
    const tester = new OpenAiCompatProvider({ baseURL, apiKey, model, presetId: id, thinking, maxRetries: 0 });
    try {
      const out = await tester.turn(
        [{ role: "user", content: "连接测试：只回复两个字「正常」" }],
        [],
        undefined,
        AbortSignal.timeout(20_000),
      );
      const text = typeof out.message.content === "string" ? out.message.content : "";
      if (out.usage && deps.onTestUsage) deps.onTestUsage(out.usage);
      return { ok: true, reply: text.trim().slice(0, 80) || "（空回复，端点可达）" };
    } catch (err) {
      return { ok: false, error: String(err).slice(0, 300) };
    }
  };
  // 模型思考强度快捷口（T-116 语义保留）：provider 热切换 + 持久化
  //（T-120 起落 persistConfig 统一写盘；完整模型 API 编辑走 /provider）
  const modelConfigGet = () => ({
    thinking: provider.getThinking(),
    model: config.provider.model,
    preset: config.provider.id,
  });
  const modelConfigSet = (thinking: string): { ok: boolean } => {
    const levels = ["off", "low", "medium", "high"];
    if (!levels.includes(thinking)) return { ok: false };
    provider.setThinking(thinking as "off" | "low" | "medium" | "high");
    config.provider.thinking = thinking as "off" | "low" | "medium" | "high";
    return { ok: persistConfig() };
  };
  return { providerGet, providerSet, providerTest, modelConfigGet, modelConfigSet };
}
