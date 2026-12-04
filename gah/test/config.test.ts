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

// 坏档兜底（工单批3-1）：config.json 写半截/坏掉时回全默认继续起服，
// 不再抛错使 main fatal——与 session/inbox/tasks「坏档跳过」口径一致
describe("config 坏档兜底", () => {
  it("半截 JSON → 回默认配置且不抛（gatewayPort=0/maxTurns=16 等）", async () => {
    const home = await tempHome();
    await writeFile(path.join(home, "config.json"), '{"gatewayPort": 1234, "maxTur', "utf8");
    const config = await loadConfig(home); // 不抛即过
    expect(config.gatewayPort).toBe(0);
    expect(config.maxTurns).toBe(16);
    expect(config.turnTimeoutMs).toBe(120_000);
    expect(config.mcp).toEqual({});
  });
});
