// admin/webstate 用例（T-128 批2 + T-126 批D 合并）：写路径走 tmp+rename
// 两行式原子替换（admin/overrides.ts 同款）；读盘 500ms TTL 缓存、写路径
// 置空缓存——「写后读必须立即可见」在 store 函数级锁定。
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { mkdtemp, readFile, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { createWebStateStore } from "../src/admin/webstate.ts";

describe("createWebStateStore 原子写（T-128 批2）", () => {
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

describe("createWebStateStore（读缓存旧值语义 + 写失效，T-126 批D）", () => {
  it("写前读回缓存旧值（500ms TTL 内）；write 后立刻 read 见新值；盘档同步", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-ws-"));
    const p = path.join(home, "web-state.json");
    const store = createWebStateStore(p);
    // 先落一版档并读一次：成功读才填充 TTL 缓存（缺档读走 catch 不缓存）
    await writeFile(p, JSON.stringify({ disabledSkills: [], disabledTools: ["fs"] }), "utf8");
    expect(store.read()).toEqual({ disabledSkills: [], disabledTools: ["fs"] });
    // 绕过 store 直接改盘 → TTL 内读仍回缓存旧值（读缓存语义基线；
    // 以下各步同步微任务级完成，必然落在 500ms 窗内）
    await writeFile(p, JSON.stringify({ disabledSkills: ["s1"], disabledTools: ["grep"] }), "utf8");
    expect(store.read()).toEqual({ disabledSkills: [], disabledTools: ["fs"] });
    // write 后立刻 read → 新值立即可见（写路径置空缓存，同毫秒读直达新档）
    expect(store.write({ disabledSkills: ["s2"], disabledTools: ["mcp"] })).toBe(true);
    expect(store.read()).toEqual({ disabledSkills: ["s2"], disabledTools: ["mcp"] });
    // 盘上档同步落定（write 的落盘产物）
    const disk = JSON.parse(await readFile(p, "utf8")) as { disabledSkills: string[] };
    expect(disk.disabledSkills).toEqual(["s2"]);
  });
});
