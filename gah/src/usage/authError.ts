// 账户类 provider 错误识别（批 3 预算闸②）：401/402/403 = key 无效、
// 余额耗尽、服务禁用——上锁停止定时类自动化，直到任一次调用成功解锁。
// 独立小模块：budget.ts 与 main.ts 共用，避免循环依赖 provider。

export function isProviderAuthError(err: unknown): boolean {
  if (!err || typeof err !== "object") return false;
  const status = (err as { status?: unknown }).status;
  if (status === 401 || status === 402 || status === 403) return true;
  // 兜底：文案含 402/Insufficient Balance（重试链末端包装后 status 仍在，
  // 此分支只防错误被改写形态）
  const msg = String(err);
  return /HTTP 40[123]\b|Insufficient Balance|invalid api key/i.test(msg);
}
