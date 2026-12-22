import { mkdtempSync, rmSync } from "node:fs";
import os from "node:os";
import path from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import {
  DEFAULT_ALWAYSON_CONFIG,
  ensureAlwaysOnConfig,
  handleAlwaysOnEvent,
  readAlwaysOnConfig,
  readAlwaysOnState,
  updateAlwaysOnConfig,
} from "../src/alwayson/alwayson.ts";

describe("alwayson 个人智能守护配置与事件引擎", () => {
  const dirs: string[] = [];
  const makeHome = () => {
    const d = mkdtempSync(path.join(os.tmpdir(), "gah-alwayson-"));
    dirs.push(d);
    return d;
  };
  afterEach(() => {
    while (dirs.length) rmSync(dirs.pop()!, { recursive: true, force: true });
  });

  it("默认配置安全友好（剪贴板默认关，其余开启），更新后原子持久化", () => {
    const home = makeHome();
    const cfg = ensureAlwaysOnConfig(home);
    expect(cfg).toEqual(DEFAULT_ALWAYSON_CONFIG);
    expect(cfg.clipboardCapture).toBe(false);
    expect(cfg.focusDnd).toBe(true);

    const updated = updateAlwaysOnConfig(home, { clipboardCapture: true, morningBrief: false });
    expect(updated.clipboardCapture).toBe(true);
    expect(updated.morningBrief).toBe(false);
    expect(readAlwaysOnConfig(home)).toEqual(updated);
  });

  it("晨报按自然日幂等、锁屏整理带 2 小时冷却与积压门槛、手动 force 可跳过节流", async () => {
    const home = makeHome();
    ensureAlwaysOnConfig(home);
    const wakes: string[] = [];
    let dreamRuns = 0;
    let backlog = 50;
    const t0 = new Date(2026, 11, 22, 9, 0, 0);

    const cb = {
      enqueueWake: async (_s: string, text: string) => {
        wakes.push(text);
        return { id: "w-" + wakes.length };
      },
      dreamRun: () => {
        dreamRuns++;
        return { ok: true };
      },
      backlogChars: () => backlog,
      now: () => t0,
    };

    // 1. 首次早起晨报触发
    const r1 = await handleAlwaysOnEvent(home, { type: "morning_brief" }, cb);
    expect(r1.accepted).toBe(true);
    expect(wakes).toHaveLength(1);

    // 2. 同日第二次被幂等拦截
    const r2 = await handleAlwaysOnEvent(home, { type: "morning_brief" }, cb);
    expect(r2.accepted).toBe(false);
    expect(r2.skipped).toBe("already_today");

    // 3. 手动点击「试跑一次」通过 force 放行
    const r3 = await handleAlwaysOnEvent(home, { type: "morning_brief", force: true }, cb);
    expect(r3.accepted).toBe(true);
    expect(wakes).toHaveLength(2);

    // 4. 锁屏整理：积压不足 200 字跳过
    const d1 = await handleAlwaysOnEvent(home, { type: "lock_dream" }, cb);
    expect(d1.accepted).toBe(false);
    expect(d1.skipped).toBe("no_backlog");

    // 5. 有积压后触发成功，随后 2 小时内进入冷却
    backlog = 1200;
    const d2 = await handleAlwaysOnEvent(home, { type: "lock_dream" }, cb);
    expect(d2.accepted).toBe(true);
    expect(dreamRuns).toBe(1);

    const d3 = await handleAlwaysOnEvent(home, { type: "lock_dream" }, cb);
    expect(d3.accepted).toBe(false);
    expect(d3.skipped).toBe("cooldown");

    // 6. 文件落地与剪贴板事件正常记入近期动态
    await handleAlwaysOnEvent(home, { type: "file_landed", title: "下载新文档", detail: "合同.pdf" }, cb);
    const st = readAlwaysOnState(home);
    expect(st.recentEvents[0].title).toBe("下载新文档");
    expect(st.lastMorningBriefDate).toBe("2026-12-22");
  });
});
