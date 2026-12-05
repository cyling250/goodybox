// webstate 读缓存直测（R5-T04 余量，运行 #5 批 D）：admin/webstate.ts 读盘
// 500ms TTL 缓存、写路径置空缓存——「写后读必须立即可见」在 store 函数级
// 锁定（main-webstate.test.ts 是 sidecar 集成口径，本文件补缓存旧值语义 +
// 写失效两条直测）。
import { mkdtemp, readFile, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { createWebStateStore } from "../src/admin/webstate.ts";

describe("createWebStateStore（读缓存旧值语义 + 写失效）", () => {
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
