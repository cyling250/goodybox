// MCP 测试总纲（用户令：确认所有 MCP 正常工作+全量 mock）：
//   1. 假 echo/fail server：适配器分支（文本回传/isError 自纠/坏 JSON）
//   2. 契约 mock 全量：goodybox-tools.json 31 件逐一 round-trip
//   3. 真 goodybox_mcp_server（exe 存在才跑）：清单与契约全等 + 只读安全
//      子集逐件实测（写类工具不做真机写，副作用由 C++ domain_tests 锁定）
import { existsSync, readFileSync } from "node:fs";
import path from "node:path";
import { execPath } from "node:process";
import { describe, expect, it } from "vitest";
import { McpManager } from "../src/mcp/client.ts";

const HERE = import.meta.dirname;
const fakeServer = path.resolve(HERE, "helpers/fake-mcp-server.mjs");
const goodyboxFake = path.resolve(HERE, "helpers/fake-goodybox-server.mjs");
const contract = JSON.parse(
  readFileSync(path.resolve(HERE, "helpers/goodybox-tools.json"), "utf8"),
) as {
  tools: Array<{ name: string; safe: boolean; args: Record<string, string> }>;
};
const names = contract.tools.map((t) => t.name);
const realServer = path.resolve(HERE, "../../build/Release/goodybox_mcp_server.exe");

/** __today__ 占位符 → 当天日期（活动日志/日报按日期取数） */
function resolveArgs(args: Record<string, string>): Record<string, string> {
  const today = new Date();
  const pad = (n: number) => String(n).padStart(2, "0");
  const todayStr = `${today.getFullYear()}-${pad(today.getMonth() + 1)}-${pad(today.getDate())}`;
  const out: Record<string, string> = {};
  for (const [k, v] of Object.entries(args)) out[k] = v === "__today__" ? todayStr : v;
  return out;
}

describe("McpManager（假 echo/fail server）", () => {
  it("list 适配 + echo 文本 + fail isError 自纠文本 + 坏 JSON 自报", async () => {
    const mgr = new McpManager({ command: execPath, args: [fakeServer] });
    const tools = await mgr.start();
    expect(tools.map((t) => t.spec.name)).toEqual(["echo", "fail"]);
    expect(tools[0]!.spec.description).toBe("原样回显");
    expect(await tools[0]!.execute(JSON.stringify({ text: "hi" }))).toBe("echo:hi");
    expect(await tools[0]!.execute("not json")).toContain("不是合法 JSON");
    const failOut = await tools[1]!.execute("{}");
    expect(failOut.startsWith("错误：")).toBe(true);
    await mgr.close();
  });
});

describe("McpManager（契约 mock 全量：31 件）", () => {
  it("tools/list 与契约全等", async () => {
    const mgr = new McpManager({ command: execPath, args: [goodyboxFake] });
    const tools = await mgr.start();
    expect(tools.map((t) => t.spec.name).sort()).toEqual([...names].sort());
    await mgr.close();
  });

  it("31 件逐一 round-trip：入参 JSON 序列化→callTool→文本结果提取", async () => {
    const mgr = new McpManager({ command: execPath, args: [goodyboxFake] });
    const tools = await mgr.start();
    for (const entry of contract.tools) {
      const tool = tools.find((t) => t.spec.name === entry.name)!;
      const out = await tool.execute(JSON.stringify({ probe: 1 }));
      const parsed = JSON.parse(out) as { tool: string; ok: boolean; args: Record<string, unknown> };
      expect(parsed.ok, entry.name).toBe(true);
      expect(parsed.tool, entry.name).toBe(entry.name);
      expect(parsed.args, entry.name).toEqual({ probe: 1 }); // 入参透传无损
    }
    await mgr.close();
  });

  it("契约清单无重名（数据完整性）", () => {
    expect(new Set(names).size).toBe(names.length);
    expect(names.length).toBe(31);
  });
});

describe.skipIf(!existsSync(realServer))("McpManager（真 goodybox_mcp_server）", () => {
  it("tools/list 与契约逐名全等（31 件，无遗漏无改名）", async () => {
    const mgr = new McpManager({ command: realServer });
    const tools = await mgr.start();
    expect(tools.map((t) => t.spec.name).sort()).toEqual([...names].sort());
    await mgr.close();
  });

  it("只读安全子集逐件实测（13 件，最小合法入参，结果非错误）", async () => {
    const mgr = new McpManager({ command: realServer });
    const tools = await mgr.start();
    const safe = contract.tools.filter((t) => t.safe);
    expect(safe.length).toBeGreaterThanOrEqual(13);
    const failures: string[] = [];
    for (const entry of safe) {
      const tool = tools.find((t) => t.spec.name === entry.name)!;
      const out = await tool.execute(JSON.stringify(resolveArgs(entry.args)));
      if (out.startsWith("错误：")) failures.push(`${entry.name}: ${out.slice(0, 120)}`);
    }
    expect(failures, failures.join("\n")).toEqual([]);
    await mgr.close();
  });
});
