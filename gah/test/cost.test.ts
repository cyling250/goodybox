// 用量估价用例（T-127 批 3）：高峰判定边界/闲时与高峰估价/缓存三分/字段缺失容错
import { describe, expect, it } from "vitest";
import { DEFAULT_PRICES, estimateCostCny, isPeak } from "../src/usage/cost.ts";

/** 北京钟点 → tsMs：北京时间 = UTC+8，UTC 时刻 = 北京时刻 − 8h（固定偏移无夏令时） */
const bj = (y: number, mo: number, d: number, h: number, mi = 0): number =>
  Date.UTC(y, mo - 1, d, h, mi) - 8 * 3600_000;

describe("isPeak 高峰判定（北京时间周一至五 9-12、14-18）", () => {
  it("周三上午 9 点起、11 点半在峰内；8:59 与 12:00-13:59 闲时", () => {
    expect(isPeak(bj(2026, 12, 2, 9, 0))).toBe(true);
    expect(isPeak(bj(2026, 12, 2, 11, 30))).toBe(true);
    expect(isPeak(bj(2026, 12, 2, 8, 59))).toBe(false);
    expect(isPeak(bj(2026, 12, 2, 12, 30))).toBe(false);
    expect(isPeak(bj(2026, 12, 2, 14, 0))).toBe(true);
    expect(isPeak(bj(2026, 12, 2, 17, 59))).toBe(true);
    expect(isPeak(bj(2026, 12, 2, 18, 0))).toBe(false);
  });

  it("周末全天闲时；晚间闲时", () => {
    expect(isPeak(bj(2026, 12, 5, 10, 0))).toBe(false); // 周六
    expect(isPeak(bj(2026, 12, 6, 10, 0))).toBe(false); // 周日
    expect(isPeak(bj(2026, 12, 2, 3, 0))).toBe(false); // 凌晨
    expect(isPeak(bj(2026, 12, 2, 22, 0))).toBe(false); // 夜间
  });
});

describe("estimateCostCny 估价（元）", () => {
  it("闲时：未命中输入按 ¥1/M、输出按 ¥4/M", () => {
    const cny = estimateCostCny({ promptTokens: 1_000_000, completionTokens: 500_000 },
      bj(2026, 12, 2, 3, 0));
    expect(cny).toBeCloseTo(1 + 2, 6); // 1 + 0.5×4
  });

  it("高峰 ×2", () => {
    const cny = estimateCostCny({ promptTokens: 1_000_000, completionTokens: 0 },
      bj(2026, 12, 2, 10, 0));
    expect(cny).toBeCloseTo(2, 6);
  });

  it("缓存命中输入按 ¥0.02/M；未命中 = prompt − 命中", () => {
    const cny = estimateCostCny(
      { promptTokens: 1_000_000, completionTokens: 0, cacheHitTokens: 600_000 },
      bj(2026, 12, 2, 3, 0),
    );
    // 0.4M×1 + 0.6M×0.02 = 0.4 + 0.012
    expect(cny).toBeCloseTo(0.412, 6);
  });

  it("字段缺失容错：无缓存字段整段按未命中；命中超 prompt 钳到 prompt", () => {
    const missing = estimateCostCny({ promptTokens: 100_000, completionTokens: 0 },
      bj(2026, 12, 2, 3, 0));
    expect(missing).toBeCloseTo(0.1, 6);
    const clamped = estimateCostCny(
      { promptTokens: 100_000, completionTokens: 0, cacheHitTokens: 500_000 },
      bj(2026, 12, 2, 3, 0),
    );
    expect(clamped).toBeCloseTo(0.1 * 0.02 + 0, 6); // 全额按命中价
  });

  it("自定义价表生效（换商只改 config.pricing）", () => {
    const cny = estimateCostCny(
      { promptTokens: 1_000_000, completionTokens: 0 },
      bj(2026, 12, 2, 3, 0),
      { inputMiss: 2, inputHit: 0.1, output: 8, peakMultiplier: 3 },
    );
    expect(cny).toBeCloseTo(2, 6);
    expect(DEFAULT_PRICES.inputHit).toBe(0.02); // 默认表未被污染
  });
});
