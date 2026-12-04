// MCP 测试总纲（用户令：确认所有 MCP 正常工作+全量 mock；T-120 随域拆分更新）：
//   1. 假 echo/fail server：McpHub 适配器分支（文本回传/isError 自纠/坏 JSON）
//   2. 契约 mock 全量：goodybox-tools.json 31 件逐一 round-trip（多 server 形态）
//   3. 真模块 server（exe 存在才跑）：goodybox_mcp_digest 工具清单与契约子集
//      全等 + 只读安全子集逐件实测（写类工具不做真机写，副作用由 C++
//      domain_tests 锁定）；九模块归属按名前缀派生，与 C++ moduleOf 同规则
import { existsSync, readFileSync } from "node:fs";
import path from "node:path";
import { execPath } from "node:process";
import { describe, expect, it } from "vitest";
import { McpHub } from "../src/mcp/client.ts";

const HERE = import.meta.dirname;
const fakeServer = path.resolve(HERE, "helpers/fake-mcp-server.mjs");
const goodyboxFake = path.resolve(HERE, "helpers/fake-goodybox-server.mjs");
const contract = JSON.parse(
  readFileSync(path.resolve(HERE, "helpers/goodybox-tools.json"), "utf8"),
) as {
  tools: Array<{ name: string; safe: boolean; args: Record<string, string> }>;
};
const names = contract.tools.map((t) => t.name);
const buildDir = path.resolve(HERE, "../../build/Release");
const realServer = path.join(buildDir, "goodybox_mcp_digest.exe");

/** 工具 → 模块归属（与 C++ McpToolsDomain.cpp moduleOf / coreToolModule 同规则） */
function moduleOf(name: string): string {
  if (name.startsWith("goodybox_calendar_")) return "calendar";
  if (name.startsWith("goodybox_todo_")) return "todo";
  if (name.startsWith("goodybox_activity_settings")) return "activity";
  if (name === "goodybox_activity_daily") return "activity";
  if (name.startsWith("goodybox_box_")) return "box";
  if (name.startsWith("goodybox_translate")) return "translate";
  if (name.startsWith("goodybox_system")) return "system";
  if (name.startsWith("goodybox_capture_history")) return "capture";
  if (name === "goodybox_capture_screenshot" || name === "goodybox_capture_ocr_image") return "capture";
  if (name.startsWith("goodybox_search_files")) return "search";
  if (name.startsWith("goodybox_digest")) return "digest";
  return "core";
}

/** __today__ 占位符 → 当天日期（活动日志/日报按日期取数） */
function resolveArgs(args: Record<string, string>): Record<string, string> {
  const today = new Date();
  const pad = (n: number) => String(n).padStart(2, "0");
  const todayStr = `${today.getFullYear()}-${pad(today.getMonth() + 1)}-${pad(today.getDate())}`;
  const out: Record<string, string> = {};
  for (const [k, v] of Object.entries(args)) out[k] = v === "__today__" ? todayStr : v;
  return out;
}

describe("McpHub（假 echo/fail server）", () => {
  it("list 适配 + echo 文本 + fail isError 自纠文本 + 坏 JSON 自报", async () => {
    const hub = new McpHub();
    await hub.reconcile([
      { key: "echo", kind: "user", title: "echo", command: execPath, args: [fakeServer], enabled: true },
    ]);
    const tools = hub.allTools();
    expect(tools.map((t) => t.spec.name)).toEqual(["echo", "fail"]);
    expect(tools[0]!.spec.description).toBe("原样回显");
    expect(await tools[0]!.execute(JSON.stringify({ text: "hi" }))).toBe("echo:hi");
    expect(await tools[0]!.execute("not json")).toContain("不是合法 JSON");
    const failOut = await tools[1]!.execute("{}");
    expect(failOut.startsWith("错误：")).toBe(true);
    expect(hub.snapshot()[0]).toMatchObject({ key: "echo", status: "connected" });
    await hub.stop();
  });

  it("reconcile 对账：停用即收口（工具面清空、状态 disabled）", async () => {
    const hub = new McpHub();
    await hub.reconcile([
      { key: "echo", kind: "user", title: "echo", command: execPath, args: [fakeServer], enabled: true },
    ]);
    expect(hub.allTools()).toHaveLength(2);
    await hub.reconcile([
      { key: "echo", kind: "user", title: "echo", command: execPath, args: [fakeServer], enabled: false },
    ]);
    expect(hub.allTools()).toHaveLength(0);
    expect(hub.snapshot()[0]).toMatchObject({ key: "echo", status: "disabled", enabled: false });
    await hub.stop();
  });

  it("失败 server 记 failed + 错误摘要，不拖累其余 server", async () => {
    const hub = new McpHub();
    await hub.reconcile([
      { key: "bad", kind: "user", title: "bad", command: "goodybox-no-such-exe-xyz", enabled: true },
      { key: "good", kind: "user", title: "good", command: execPath, args: [fakeServer], enabled: true },
    ]);
    const snap = Object.fromEntries(hub.snapshot().map((s) => [s.key, s]));
    expect(snap["good"]?.status).toBe("connected");
    expect(snap["bad"]?.status).toBe("failed");
    expect(snap["bad"]?.error).toBeTruthy();
    expect(hub.allTools().length).toBe(2); // 仅 good 的两件工具
    await hub.stop();
  });
});

describe("McpHub（契约 mock 全量：31 件，多 server 形态）", () => {
  it("tools/list 与契约全等", async () => {
    const hub = new McpHub();
    await hub.reconcile([
      { key: "all", kind: "user", title: "all", command: execPath, args: [goodyboxFake], enabled: true },
    ]);
    expect(hub.allTools().map((t) => t.spec.name).sort()).toEqual([...names].sort());
    await hub.stop();
  });

  it("31 件逐一 round-trip：入参 JSON 序列化→callTool→文本结果提取", async () => {
    const hub = new McpHub();
    await hub.reconcile([
      { key: "all", kind: "user", title: "all", command: execPath, args: [goodyboxFake], enabled: true },
    ]);
    const tools = hub.allTools();
    for (const entry of contract.tools) {
      const tool = tools.find((t) => t.spec.name === entry.name)!;
      const out = await tool.execute(JSON.stringify({ probe: 1 }));
      const parsed = JSON.parse(out) as { tool: string; ok: boolean; args: Record<string, unknown> };
      expect(parsed.ok, entry.name).toBe(true);
      expect(parsed.tool, entry.name).toBe(entry.name);
      expect(parsed.args, entry.name).toEqual({ probe: 1 }); // 入参透传无损
    }
    await hub.stop();
  });

  it("契约清单无重名（数据完整性）", () => {
    expect(new Set(names).size).toBe(names.length);
    expect(names.length).toBe(31);
  });
});

describe.skipIf(!existsSync(realServer))("McpHub（真 goodybox_mcp_digest）", () => {
  const digestNames = names.filter((n) => moduleOf(n) === "digest");

  it("tools/list 与契约 digest 子集逐名全等（拆分后单模块只暴露本域）", async () => {
    expect(digestNames.length).toBe(6); // write/read_daily + write/read_monthly + list/search
    const hub = new McpHub();
    await hub.reconcile([
      { key: "digest", kind: "builtin", title: "摘要", command: realServer, enabled: true },
    ]);
    expect(hub.allTools().map((t) => t.spec.name).sort()).toEqual([...digestNames].sort());
    await hub.stop();
  });

  it("digest 只读安全子集逐件实测（最小合法入参，结果非错误）", async () => {
    const hub = new McpHub();
    await hub.reconcile([
      { key: "digest", kind: "builtin", title: "摘要", command: realServer, enabled: true },
    ]);
    const tools = hub.allTools();
    const safe = contract.tools.filter((t) => t.safe && moduleOf(t.name) === "digest");
    expect(safe.length).toBeGreaterThanOrEqual(4);
    const failures: string[] = [];
    for (const entry of safe) {
      const tool = tools.find((t) => t.spec.name === entry.name)!;
      const out = await tool.execute(JSON.stringify(resolveArgs(entry.args)));
      if (out.startsWith("错误：")) failures.push(`${entry.name}: ${out.slice(0, 120)}`);
    }
    expect(failures, failures.join("\n")).toEqual([]);
    await hub.stop();
  });
});
