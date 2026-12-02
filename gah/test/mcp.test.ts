// MCP 适配用例：假 server 钉适配两分支（文本回传/isError 自纠/坏 JSON）；
// 真 goodybox_mcp_server 集成（exe 存在才跑）：域工具清单与只读探针
import { existsSync } from "node:fs";
import path from "node:path";
import { execPath } from "node:process";
import { describe, expect, it } from "vitest";
import { McpManager } from "../src/mcp/client.ts";

const fakeServer = path.resolve(import.meta.dirname, "helpers/fake-mcp-server.mjs");
const realServer = path.resolve(
  import.meta.dirname,
  "../../build/Release/goodybox_mcp_server.exe",
);

describe("McpManager（假 server）", () => {
  it("list 适配 + echo 文本 + fail isError 自纠文本 + 坏 JSON 自报", async () => {
    const mgr = new McpManager({ command: execPath, args: [fakeServer] });
    const tools = await mgr.start();
    expect(tools.map((t) => t.spec.name)).toEqual(["echo", "fail"]);
    expect(tools[0].spec.description).toBe("原样回显");
    expect(tools[0].spec.parameters).toHaveProperty("properties");
    expect(await tools[0].execute(JSON.stringify({ text: "hi" }))).toBe("echo:hi");
    expect(await tools[0].execute("not json")).toContain("不是合法 JSON");
    const failOut = await tools[1].execute("{}");
    expect(failOut.startsWith("错误：")).toBe(true);
    expect(failOut).toContain("故意失败");
    await mgr.close();
  });
});

describe.skipIf(!existsSync(realServer))("McpManager（真 goodybox_mcp_server）", () => {
  it("域工具全列出（≥24 件、goodybox_ 前缀）+ system_info 只读探针可达", async () => {
    const mgr = new McpManager({ command: realServer });
    const tools = await mgr.start();
    expect(tools.length).toBeGreaterThanOrEqual(24);
    for (const t of tools) {
      expect(t.spec.name.startsWith("goodybox_")).toBe(true);
    }
    const info = tools.find((t) => t.spec.name === "goodybox_system_info");
    expect(info).toBeDefined();
    const out = await info!.execute("{}");
    expect(out.length).toBeGreaterThan(0);
    expect(out.startsWith("错误：")).toBe(false);
    await mgr.close();
  });
});
