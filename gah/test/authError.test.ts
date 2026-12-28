// 账户类 provider 错误识别矩阵（D3 测试保护网）：401/402/403 = key 无效、
// 余额耗尽、服务禁用 → 降级上锁（true）；其余错误形态透传（false）。
// 锁定实现三分支：非对象短路、status 白名单、文案兜底正则
import { describe, expect, it } from "vitest";
import { ProviderError } from "../src/provider/provider.ts";
import { isProviderAuthError } from "../src/usage/authError.ts";

describe("isProviderAuthError", () => {
  it("status 矩阵：401/402/403 判真（降级上锁）；其余状态码与非白名单状态判假", () => {
    expect(isProviderAuthError(new ProviderError("HTTP 401：auth", 401, false))).toBe(true);
    expect(isProviderAuthError(new ProviderError("HTTP 402：Insufficient Balance", 402, false))).toBe(true);
    expect(isProviderAuthError(new ProviderError("HTTP 403：forbidden", 403, false))).toBe(true);
    // 非账户错误透传：普通请求错误/限流/网关故障不触发降级
    expect(isProviderAuthError(new ProviderError("HTTP 400：bad request", 400, false))).toBe(false);
    expect(isProviderAuthError(new ProviderError("HTTP 429：rate limited", 429, true))).toBe(false);
    expect(isProviderAuthError(new ProviderError("HTTP 500：server error", 500, true))).toBe(false);
  });

  it("非对象输入透传：null/原始值即使文案带 402 也不判真（实现的短路分支）", () => {
    expect(isProviderAuthError(null)).toBe(false);
    expect(isProviderAuthError(undefined)).toBe(false);
    expect(isProviderAuthError(42)).toBe(false);
    expect(isProviderAuthError("HTTP 402：Insufficient Balance")).toBe(false);
  });

  it("文案兜底（status 丢失的改写形态）：HTTP 40x / 余额 / 密钥无效关键词判真", () => {
    // 兜底按 String(err) 匹配：Error 形态（含重试链包装）的文案参与匹配
    expect(isProviderAuthError(new Error("retry wrapper: HTTP 402 上游返回"))).toBe(true);
    expect(isProviderAuthError(new Error("HTTP 403 forbidden"))).toBe(true);
    expect(isProviderAuthError(new Error("Insufficient Balance"))).toBe(true);
    expect(isProviderAuthError(new Error("insufficient balance"))).toBe(true); // 大小写不敏感
    expect(isProviderAuthError(new ProviderError("上游报 invalid api key", null, false))).toBe(true);
  });

  it("词边界不误报：相似状态码（HTTP 4012）与普通网络错误判假", () => {
    expect(isProviderAuthError(new Error("HTTP 4012 upstream glitch"))).toBe(false);
    expect(isProviderAuthError(new Error("HTTP 5002 gateway"))).toBe(false);
    expect(isProviderAuthError(new ProviderError("网络错误：ECONNRESET", null, true))).toBe(false);
    expect(isProviderAuthError({})).toBe(false); // 无 status、String 化无命中的普通对象
  });
});
