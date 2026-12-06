// ============================================================
// 日预算熔断（T-127 批 3）：保证不再出现无感超支。两道闸——
//   ①预算闸：当日估算 ≥ 日预算（config.budget.dailyCny，缺省 2，0=关）
//   ②账户闸：provider 报 401/402/403（key 无效/余额耗尽/禁用）后上锁
// 只拦无历史的定时类 run（蓝图原则⑤：预算只管自动化，对话与手动派活
// 不拦）；每道闸每天至多发一条托盘通知（写 outbox 通知件由 main 负责，
// 本件只判「今天这条通知发没发过」）；任一次模型调用成功即解锁账户闸。
// ============================================================

import { isProviderAuthError } from "./authError.ts";

export type BudgetCause = "budget" | "account";

export interface BudgetGate {
  blocked: boolean;
  cause: BudgetCause | null;
  /** 该闸今天还没发过通知（main 据此写 outbox 通知件） */
  notice: boolean;
}

export interface BudgetGuard {
  /** 定时类 run 开跑前问闸；dailyCny=0 时预算闸常开（账户闸仍生效） */
  gate(todayUsedCny: number): BudgetGate;
  /** provider 调用失败后喂进来：401/402/403 上锁；返回是否需发通知 */
  noteProviderError(err: unknown): BudgetGate;
  /** 任一次模型调用成功（含对话/手动）即解锁账户闸 */
  noteSuccess(): void;
  isLocked(): boolean;
}

const localDay = (ms: number): string => {
  const d = new Date(ms);
  const pad = (n: number) => String(n).padStart(2, "0");
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}`;
};

export function createBudgetGuard(opts: { dailyCny: number; nowMs?: () => number }): BudgetGuard {
  const now = opts.nowMs ?? Date.now;
  let locked = false;
  let lastBudgetNoticeDay = "";
  let lastAccountNoticeDay = "";

  return {
    gate(todayUsedCny: number): BudgetGate {
      const day = localDay(now());
      if (locked) {
        const notice = lastAccountNoticeDay !== day;
        if (notice) lastAccountNoticeDay = day;
        return { blocked: true, cause: "account", notice };
      }
      if (opts.dailyCny > 0 && todayUsedCny >= opts.dailyCny) {
        const notice = lastBudgetNoticeDay !== day;
        if (notice) lastBudgetNoticeDay = day;
        return { blocked: true, cause: "budget", notice };
      }
      return { blocked: false, cause: null, notice: false };
    },

    noteProviderError(err: unknown): BudgetGate {
      if (!isProviderAuthError(err)) return { blocked: locked, cause: locked ? "account" : null, notice: false };
      locked = true;
      const day = localDay(now());
      const notice = lastAccountNoticeDay !== day;
      if (notice) lastAccountNoticeDay = day;
      return { blocked: true, cause: "account", notice };
    },

    noteSuccess(): void {
      locked = false;
    },

    isLocked(): boolean {
      return locked;
    },
  };
}
