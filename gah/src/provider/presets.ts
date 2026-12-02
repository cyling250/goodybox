// ============================================================
// provider 预设：开箱可用的 OpenAI 兼容云端点（蓝图 §4）。
// M0 只实测 DeepSeek；glm/openai 预设先落位，M3 逐商实测校准。
// ============================================================

export interface ProviderPreset {
  id: string;
  label: string;
  baseURL: string;
  model: string;
  contextTokens: number;
  /** API key 的环境变量名（key 经 GoodyBox Settings 注入，不落 GAH 盘） */
  apiKeyEnv: string;
}

export const PROVIDER_PRESETS: Record<string, ProviderPreset> = {
  deepseek: {
    id: "deepseek",
    label: "DeepSeek",
    baseURL: "https://api.deepseek.com/v1",
    model: "deepseek-chat",
    contextTokens: 131072,
    apiKeyEnv: "DEEPSEEK_API_KEY",
  },
  glm: {
    id: "glm",
    label: "GLM (open.bigmodel.cn)",
    baseURL: "https://open.bigmodel.cn/api/paas/v4",
    model: "glm-4-flash",
    contextTokens: 131072,
    apiKeyEnv: "GLM_API_KEY",
  },
  openai: {
    id: "openai",
    label: "OpenAI",
    baseURL: "https://api.openai.com/v1",
    model: "gpt-4o-mini",
    contextTokens: 128000,
    apiKeyEnv: "OPENAI_API_KEY",
  },
};

export const DEFAULT_PRESET_ID = "deepseek";
