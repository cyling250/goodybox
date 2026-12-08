// ============================================================
// 做梦游标与调度状态（T-127 批 4）：dream/state.json 持久两件事——
//   cursorTsMs：主时间线+对话转录的消化水位（回看 10 分钟重叠，防切块边界丢行）
//   lastRunAtMs：开跑即写（防同晚重复触发；机器没开机顺延，游标保证不丢）
// 读写同步小文件（单行 JSON，读失败回默认档不炸——坏档纪律同 inbox 容错）。
// ============================================================

import { existsSync, mkdirSync, readFileSync, renameSync, writeFileSync } from "node:fs";
import path from "node:path";

export interface DreamState {
  /** 转录消化水位 ms（已处理到的最大行时刻；含 10 分钟重叠回看） */
  cursorTsMs: number;
  /** 上次做梦开跑时刻（开跑即写，防重复调度） */
  lastRunAtMs: number;
}

export function readDreamState(home: string): DreamState {
  try {
    const raw = readFileSync(path.join(home, "dream", "state.json"), "utf8");
    const o = JSON.parse(raw) as Partial<DreamState>;
    return {
      cursorTsMs: typeof o.cursorTsMs === "number" ? o.cursorTsMs : 0,
      lastRunAtMs: typeof o.lastRunAtMs === "number" ? o.lastRunAtMs : 0,
    };
  } catch {
    return { cursorTsMs: 0, lastRunAtMs: 0 };
  }
}

export function writeDreamState(home: string, state: DreamState): void {
  const dir = path.join(home, "dream");
  mkdirSync(dir, { recursive: true });
  const file = path.join(dir, "state.json");
  const tmp = file + ".tmp";
  writeFileSync(tmp, JSON.stringify(state, null, 2) + "\n", "utf8");
  renameSync(tmp, file); // 原子替换（overrides/config 同款）
}

/** 同一本地日判定（做梦「今天没跑过」口径） */
export function sameLocalDay(aMs: number, bMs: number): boolean {
  const a = new Date(aMs);
  const b = new Date(bMs);
  return (
    a.getFullYear() === b.getFullYear() &&
    a.getMonth() === b.getMonth() &&
    a.getDate() === b.getDate()
  );
}

/** 目录存在性顺手查（调度 tick 判积压前的快速短路用不到时省 IO） */
export function dreamDirExists(home: string, sub: string): boolean {
  return existsSync(path.join(home, "dream", sub));
}
