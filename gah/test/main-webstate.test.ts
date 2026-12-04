// main webstate 读盘缓存（工单批3-10）集成用例：起真 sidecar（临时端口、
// 本地不出网），走网关写（/skills/toggle）后立即读（/skills）——写路径置空
// 缓存的失效正确性。500ms TTL 内的非失效读会回旧值，本用例即锁「写后读必须
// 立即可见」这条行为语义不变线。
// 收尾纪律：杀掉 sidecar 进程并等退出，不留 node 残留（会干扰后续验收）。
import { mkdir, mkdtemp, readFile, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { spawn, type ChildProcess } from "node:child_process";
import { execPath } from "node:process";
import { afterEach, describe, expect, it } from "vitest";

let child: ChildProcess | null = null;

afterEach(async () => {
  if (child && child.exitCode === null) {
    child.kill("SIGKILL");
    await new Promise<void>((resolve) => child!.once("exit", () => resolve()));
  }
  child = null;
});

describe("main webstate 缓存（集成：写后立即读可见）", () => {
  it("toggle 写 → 紧接着读，禁用状态立即可见（缓存失效正确）", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-mainws-"));
    // 一件最小技能（toggle 有对象可关）
    await mkdir(path.join(home, "skills", "demo"), { recursive: true });
    await writeFile(
      path.join(home, "skills", "demo", "SKILL.md"),
      "---\nname: demo\ndescription: 测试技能\n---\n正文\n",
      "utf8",
    );
    // 起真 sidecar：GAH_HOME 指临时家目录；剥离 MCP 目录注入——保证子进程
    // 不拉起任何 MCP server（测试进程零残留红线）
    const env = { ...process.env };
    for (const k of ["GAH_HOME", "GAH_MCP_DIR", "GAH_MCP_SERVER", "GAH_OVERRIDES_FILE"]) delete env[k];
    env.GAH_HOME = home;
    child = spawn(execPath, [path.resolve(import.meta.dirname, "../src/main.ts")], { env });
    child.stdout!.setEncoding("utf8");
    let out = "";
    const gatewayLine: Promise<string> = new Promise((resolve, reject) => {
      const onData = (chunk: string) => {
        out += chunk;
        const m = /gah gateway: (\S+)/.exec(out);
        if (m) {
          child!.stdout!.off("data", onData);
          resolve(m[1]!);
        }
      };
      child!.stdout!.on("data", onData);
      child!.once("exit", (code) => reject(new Error(`sidecar 提前退出（${code}）\n${out}`)));
      setTimeout(() => reject(new Error(`12s 未等到网关行\n${out}`)), 12_000).unref?.();
    });
    const base = await gatewayLine;
    // stdout 行形如 http://127.0.0.1:<port>/?token=<hex>——拆 origin 与 token
    //（token 走查询串鉴权，直接拼路径会把路径并进 token 值）
    const url = new URL(base);
    const root = url.origin;
    const token = url.searchParams.get("token") ?? "";

    const get = async (p: string) =>
      (await fetch(`${root}${p}?token=${token}`)).json() as Promise<{
        skills: Array<{ name: string; enabled: boolean }>;
      }>;
    const initial = await get("/skills");
    expect(initial.skills.find((s) => s.name === "demo")?.enabled).toBe(true);

    // 写（toggle 关 demo）后立即读——两次请求间隔必然 < 500ms TTL，
    // 旧缓存若未失效这里会读到 enabled=true
    const post = await fetch(`${root}/skills/toggle?token=${token}`, {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ name: "demo", enabled: false }),
    });
    expect(((await post.json()) as { ok: boolean }).ok).toBe(true);
    const after = await get("/skills");
    expect(after.skills.find((s) => s.name === "demo")?.enabled).toBe(false);

    // 盘上档同步落定（TTL 过后读盘也一致——语义基线）
    const disk = JSON.parse(await readFile(path.join(home, "web-state.json"), "utf8")) as {
      disabledSkills: string[];
    };
    expect(disk.disabledSkills).toContain("demo");
  }, 25000);
});
