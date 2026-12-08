// ============================================================
// 用量估价（T-127 批 3）：官方价表（元/百万 token）+ 高峰判定 + 单次调用
// 估价。纯函数零 IO——记账在 db.usage_log（main 统一入口），估价只是把
// tokens 换算成钱；口径以平台账单为准（尽力估算，DeepSeek flash 价）。
// 缓存规则：DeepSeek prompt_tokens = 命中 + 未命中，未命中按差值回推，
// 缓存字段缺失（旧数据/他商）整段按未命中保守计。
// ============================================================

import type { Usage } from "../provider/types.ts";

export interface PriceTable {
  /** 闲时价（元/百万 token）：缓存未命中输入 */
  inputMiss: number;
  /** 闲时价：缓存命中输入 */
  inputHit: number;
  /** 闲时价：输出 */
  output: number;
  /** 高峰倍率（DeepSeek 现行 ×2） */
  peakMultiplier: number;
}

export const DEFAULT_PRICES: PriceTable = {
  inputMiss: 1,
  inputHit: 0.02,
  output: 4,
  peakMultiplier: 2,
};

/**
 * 高峰判定（DeepSeek 现行规则）：北京时间周一至周五 9:00–12:00、
 * 14:00–18:00；其余（含周末）闲时。北京时间固定 UTC+8 无夏令时——
 * 平移后按 UTC 分量判定，不依赖本机时区。
 */
export function isPeak(tsMs: number): boolean {
  const bj = new Date(tsMs + 8 * 3600_000);
  const day = bj.getUTCDay(); // 0=周日
  if (day === 0 || day === 6) return false;
  const h = bj.getUTCHours() + bj.getUTCMinutes() / 60;
  return (h >= 9 && h < 12) || (h >= 14 && h < 18);
}

/**
 * 单次模型调用估价（元）。tokens 换算：命中输入按命中价、其余输入按未
 * 命中价（promptTokens − 命中，负值钳 0）、输出按输出价；高峰时段整单 ×2。
 */
export function estimateCostCny(
  usage: Pick<Usage, "promptTokens" | "completionTokens"> &
    Partial<Pick<Usage, "cacheHitTokens">>,
  tsMs: number,
  prices: PriceTable = DEFAULT_PRICES,
): number {
  const hit = Math.min(usage.cacheHitTokens ?? 0, Math.max(usage.promptTokens, 0));
  const miss = Math.max(usage.promptTokens - hit, 0);
  const raw =
    (miss * prices.inputMiss + hit * prices.inputHit + usage.completionTokens * prices.output) /
    1_000_000;
  return isPeak(tsMs) ? raw * prices.peakMultiplier : raw;
}
