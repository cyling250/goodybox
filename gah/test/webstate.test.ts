// admin/webstate 用例（工单批2）：写路径走 tmp+rename 两行式原子替换
//（admin/overrides.ts 同款）。可观察形态：tmp 路径被占死时写入必失败且
// 正式档不被直写（证明落盘经 tmp）；正常写后 .tmp 不残留、写后读立即可见
//（既有缓存失效语义不变）。不追求真中断模拟。
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { createWebStateStore } from "../src/admin/webstate.ts";

describe("createWebStateStore 原子写（批2）", () => {
  it("tmp 被占 → 写失败返回 false 且正式档不被直写；正常写 → 落盘且无 .tmp 残留", () => {
    const dir = mkdtempSync(path.join(tmpdir(), "gah-ws-"));
    const p = path.join(dir, "web-state.json");
    const store = createWebStateStore(p);
    // 占住 tmp 路径（目录）：writeFileSync(tmp) 必失败 → 整个写以 false 收场，
    // 正式档不出现（若是旧直写实现，这里会写出正式档并返回 true）
    mkdirSync(p + ".tmp");
    expect(store.write({ disabledSkills: ["x"], disabledTools: [] })).toBe(false);
    expect(existsSync(p)).toBe(false);
    rmSync(p + ".tmp", { recursive: true }); // 占位物是目录
    // 正常路径：rename 完成 → 正式档就位、tmp 不残留
    expect(store.write({ disabledSkills: [], disabledTools: ["goodybox_fs_read"] })).toBe(true);
    expect(JSON.parse(readFileSync(p, "utf8"))).toEqual({
      disabledSkills: [],
      disabledTools: ["goodybox_fs_read"],
    });
    expect(existsSync(p + ".tmp")).toBe(false);
    // 写后读立即可见（既有「写即失效缓存」语义不变）
    expect(store.read().disabledTools).toEqual(["goodybox_fs_read"]);
  });
});
