// config 用例（工单批1-5）：T-120 前旧形单 server 配置迁移——
// 加载期内存迁移到 servers.custom（enabled），只读不写回（盘上旧键原样保留，
// 下次保存 provider/MCP 时才落成新结构）
import { mkdtemp, readFile, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { loadConfig } from "../src/config/config.ts";

async function tempHome(): Promise<string> {
  return mkdtemp(path.join(tmpdir(), "gah-cfg-"));
}

describe("config 旧形单 server 配置迁移（T-120）", () => {
  it("旧形 {command,args} 顶层键 → 加载后迁移为 servers.custom 且 enabled", async () => {
    const home = await tempHome();
    await writeFile(
      path.join(home, "config.json"),
      JSON.stringify({ mcp: { command: "C:\\tools\\greeter.exe", args: ["--port", "9"] } }),
      "utf8",
    );
    const config = await loadConfig(home);
    expect(config.mcp.servers?.custom).toEqual({
      command: "C:\\tools\\greeter.exe",
      args: ["--port", "9"],
      enabled: true,
    });
  });

  it("迁移只读不写回：重新读盘旧键原样保留、无 servers 新键、字节级未动", async () => {
    const home = await tempHome();
    const rawText = JSON.stringify({ mcp: { command: "C:\\tools\\greeter.exe", args: ["--port", "9"] } });
    await writeFile(path.join(home, "config.json"), rawText, "utf8");
    await loadConfig(home);
    // 加载器不落盘：文件字节级一致（写回只发生在网页保存 provider/MCP 时）
    expect(await readFile(path.join(home, "config.json"), "utf8")).toBe(rawText);
    const disk = JSON.parse(await readFile(path.join(home, "config.json"), "utf8")) as {
      mcp: Record<string, unknown>;
    };
    expect(disk.mcp.command).toBe("C:\\tools\\greeter.exe");
    expect(disk.mcp.args).toEqual(["--port", "9"]);
    expect(disk.mcp.servers).toBeUndefined();
  });

  it("servers 已有内容时不迁移（新结构优先，旧键不并入）", async () => {
    const home = await tempHome();
    await writeFile(
      path.join(home, "config.json"),
      JSON.stringify({
        mcp: {
          command: "C:\\old\\legacy.exe",
          servers: { mine: { command: "C:\\new\\mine.exe", enabled: false } },
        },
      }),
      "utf8",
    );
    const config = await loadConfig(home);
    expect(config.mcp.servers).toEqual({ mine: { command: "C:\\new\\mine.exe", enabled: false } });
    expect(config.mcp.servers?.custom).toBeUndefined();
  });
});

// 去 builtin：内置九模块 server 删除（改 goodybox-cli.exe 直调），
// 旧档 mcp.builtin 键加载即丢弃——不进内存配置，后续 persistConfig 也不回写
describe("config 旧档 mcp.builtin 键迁移（去 builtin）", () => {
  it("旧档含 mcp.builtin → 加载后该键不存在（不崩溃），servers 等其余键照常读取", async () => {
    const home = await tempHome();
    await writeFile(
      path.join(home, "config.json"),
      JSON.stringify({
        mcp: {
          builtin: { digest: { enabled: false }, calendar: { enabled: true } },
          servers: { mine: { command: "C:\\x\\mine.exe", enabled: true } },
        },
      }),
      "utf8",
    );
    const config = await loadConfig(home);
    expect((config.mcp as unknown as Record<string, unknown>).builtin).toBeUndefined();
    expect(config.mcp.servers?.mine).toEqual({ command: "C:\\x\\mine.exe", enabled: true });
  });

  it("无 builtin 键 = 正常态：仅 servers 的配置加载不变形", async () => {
    const home = await tempHome();
    await writeFile(
      path.join(home, "config.json"),
      JSON.stringify({ mcp: { servers: { a: { command: "x.exe" } } } }),
      "utf8",
    );
    const config = await loadConfig(home);
    expect(config.mcp).toEqual({ servers: { a: { command: "x.exe" } } });
  });
});

// 坏档兜底（工单批3-1）：config.json 写半截/坏掉时回全默认继续起服，
// 不再抛错使 main fatal——与 session/inbox/tasks「坏档跳过」口径一致
describe("config 坏档兜底", () => {
  it("半截 JSON → 回默认配置且不抛（gatewayPort=0/maxTurns=32 等）", async () => {
    const home = await tempHome();
    await writeFile(path.join(home, "config.json"), '{"gatewayPort": 1234, "maxTur', "utf8");
    const config = await loadConfig(home); // 不抛即过
    expect(config.gatewayPort).toBe(0);
    expect(config.maxTurns).toBe(32);
    expect(config.turnTimeoutMs).toBe(120_000);
    expect(config.mcp).toEqual({});
  });

  // R5-03：回默认前坏档改名 .bad 留证——否则后续 persistConfig /
  // migrateProviderFromIni 写回会把 provider 节（API Key）无证覆盖
  it("坏档 → 回默认 + 改名 config.json.bad 留证（原 config.json 不存在）", async () => {
    const home = await tempHome();
    const broken = '{"gatewayPort": 1234, "provider": {"apiKey": "sk-x", "model": "m';
    await writeFile(path.join(home, "config.json"), broken, "utf8");
    const config = await loadConfig(home);
    expect(config.gatewayPort).toBe(0);
    expect(config.provider.apiKey).toBeUndefined(); // 回默认，坏档内容不混入
    expect(await readFile(path.join(home, "config.json.bad"), "utf8")).toBe(broken);
    await expect(readFile(path.join(home, "config.json"), "utf8")).rejects.toThrow();
  });

  it("合法档 → 原样解析且不产生 .bad", async () => {
    const home = await tempHome();
    await writeFile(path.join(home, "config.json"), JSON.stringify({ gatewayPort: 5 }), "utf8");
    const config = await loadConfig(home);
    expect(config.gatewayPort).toBe(5);
    await expect(readFile(path.join(home, "config.json.bad"), "utf8")).rejects.toThrow();
  });

  it("无文件 → 全默认且无 .bad（不留空证）", async () => {
    const home = await tempHome();
    const config = await loadConfig(home);
    expect(config.gatewayPort).toBe(0);
    expect(config.maxTurns).toBe(32);
    await expect(readFile(path.join(home, "config.json.bad"), "utf8")).rejects.toThrow();
  });
});
