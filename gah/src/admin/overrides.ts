// ============================================================
// admin/overrides：内置两件套 CRON 覆盖读写（T-127 批 2 改口径：归纳+待办
// 合并 digest 每 2 小时、月报 monthly 每晚；原 todo 独立键退役）。
// 跨进程文件协议：GAH 写、GoodyBox AgentInboxModule 读，对齐
// ExternalSyncWatcher dirty 先例；路径由 GoodyBox 经环境变量注入
// （GAH_OVERRIDES_FILE），tmp+rename 原子替换。
// 批 6 自 main.ts 按域拆出（行为等价，基准 = 既有全部用例）。
// T-147 用户决议：内置任务可启停——paused 数组（"digest"/"monthly"），
// 暂停 = 到点不唤醒 agent（不烧 token）；AgentInboxModule 消费。
// ============================================================

import { existsSync, mkdirSync, readFileSync, renameSync, writeFileSync } from "node:fs";
import path from "node:path";
import { cronValid } from "../schedule/cron.ts";

export const BUILTIN_DEFAULTS = {
  digestCron: "0 */2 * * *",
  monthlyCron: "0 21 * * *",
};

export type BuiltinOverrides = typeof BUILTIN_DEFAULTS;

export type BuiltinFull = BuiltinOverrides & { paused: string[] };

export function createOverrides(overridesPath: string): {
  read(): BuiltinFull;
  write(patch: Record<string, unknown>): boolean;
} {
  // 旧数字键兼容（T-116 改口径前的遗留档）：N 小时→"0 */N * * *"、H 点→"0 H * * *"
  //（todoIntervalHours 旧键随待办任务退役忽略，T-127 批 2）
  const legacyCron = (raw: Record<string, unknown>): Partial<BuiltinOverrides> => {
    const out: Partial<BuiltinOverrides> = {};
    const n = raw.digestIntervalHours;
    if (typeof n === "number" && n > 0 && n <= 23) out.digestCron = `0 */${n} * * *`;
    const h = raw.monthlyHour;
    if (typeof h === "number" && h >= 0 && h <= 23) out.monthlyCron = `0 ${h} * * *`;
    return out;
  };
  const read = (): BuiltinFull => {
    const base: BuiltinFull = { ...BUILTIN_DEFAULTS, paused: [] };
    try {
      if (overridesPath && existsSync(overridesPath)) {
        const raw = JSON.parse(readFileSync(overridesPath, "utf8")) as Record<string, unknown>;
        for (const k of Object.keys(BUILTIN_DEFAULTS) as Array<keyof typeof BUILTIN_DEFAULTS>) {
          if (typeof raw[k] === "string" && cronValid(raw[k])) base[k] = raw[k];
        }
        // T-147：paused 数组（digest/monthly 子集）
        if (Array.isArray(raw.paused))
          base.paused = raw.paused.filter((v): v is string => typeof v === "string");
        // 旧键只在缺新键时兜底（迁移兼容，写回时被新键覆盖）
        for (const [k, v] of Object.entries(legacyCron(raw))) {
          if (!(typeof raw[k] === "string" && cronValid(raw[k]))) base[k as keyof typeof base] = v as never;
        }
      }
    } catch {}
    return base;
  };
  const write = (patch: Record<string, unknown>): boolean => {
    if (!overridesPath) return false;
    try {
      mkdirSync(path.dirname(overridesPath), { recursive: true });
      const current = read();
      for (const k of Object.keys(BUILTIN_DEFAULTS) as Array<keyof typeof BUILTIN_DEFAULTS>) {
        if (typeof patch[k] === "string" && cronValid(patch[k] as string))
          current[k] = patch[k] as never;
      }
      if (Array.isArray(patch.paused))
        current.paused = patch.paused.filter((v): v is string => typeof v === "string");
      const tmp = overridesPath + ".tmp";
      writeFileSync(tmp, JSON.stringify(current, null, 2), "utf8");
      renameSync(tmp, overridesPath); // 原子替换（dirty 协议同款）
      return true;
    } catch {
      return false;
    }
  };
  return { read, write };
}
