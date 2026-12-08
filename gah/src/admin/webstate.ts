// ============================================================
// admin/webstate：web 开关状态读写（T-115 技能/MCP 页逐项开关）。
// GAH_HOME/web-state.json，重启保持；提示词装配与模型工具面读取时
// 过滤。工具名读时经旧→新归一（T-120 拆分改名迁移：旧档开关状态
// 无损落到新名，文件本身不重写）。
// 批 6 自 main.ts 按域拆出（行为等价，基准 = 既有全部用例）。
// ============================================================

import { readFileSync, renameSync, writeFileSync } from "node:fs";
import { normalizeToolName } from "../mcp/modules.ts";

export type WebState = { disabledSkills: string[]; disabledTools: string[] };

export function createWebStateStore(webStatePath: string): {
  read(): WebState;
  write(state: WebState): boolean;
} {
  // 读盘缓存（批 3 切口，随域搬移）：toolEnabled 每轮 ~30 次调用、每次全量
  // readFileSync 不划算：500ms TTL；写路径成功即置空缓存——写后读必须立即可见，
  // 行为语义不变；读失败（坏档/暂缺）不缓存，下次调用自然重读盘
  const WEBSTATE_TTL_MS = 500;
  let webStateCache: { atMs: number; value: WebState } | null = null;
  const read = (): WebState => {
    const cached = webStateCache;
    if (cached && Date.now() - cached.atMs < WEBSTATE_TTL_MS) return cached.value;
    try {
      const raw = JSON.parse(readFileSync(webStatePath, "utf8")) as {
        disabledSkills?: unknown;
        disabledTools?: unknown;
      };
      const value: WebState = {
        disabledSkills: Array.isArray(raw.disabledSkills) ? (raw.disabledSkills as string[]) : [],
        disabledTools: Array.isArray(raw.disabledTools)
          ? (raw.disabledTools as string[]).map(normalizeToolName)
          : [],
      };
      webStateCache = { atMs: Date.now(), value };
      return value;
    } catch {
      return { disabledSkills: [], disabledTools: [] };
    }
  };
  const write = (state: WebState): boolean => {
    try {
      // tmp+rename 两行式原子替换（admin/overrides.ts 同款）：半写档不会以
      // 正式名可见（崩溃/断电安全），读侧坏档兜底不背新锅
      const tmp = webStatePath + ".tmp";
      writeFileSync(tmp, JSON.stringify(state, null, 2) + "\n", "utf8");
      renameSync(tmp, webStatePath);
      webStateCache = null; // 立即失效：同毫秒内的后续读直达新档
      return true;
    } catch {
      return false;
    }
  };
  return { read, write };
}
