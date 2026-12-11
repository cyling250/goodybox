// MCP 测试总纲（用户令：确认所有 MCP 正常工作+全量 mock；T-120 随域拆分更新，
// goodybox-cli 切换删除内置九模块：跨语言目录镜像与真模块 exe 用例随之移除）：
//   1. 假 echo/fail server：McpHub 适配器分支（文本回传/isError 自纠/坏 JSON）
//      + 零 server 空集（allTools 空、快照空）
//   2. 契约 mock 全量：goodybox-tools.json 31 件逐一 round-trip（多 server 形态）
import { readFileSync } from "node:fs";
import path from "node:path";
import { execPath } from "node:process";
import { describe, expect, it } from "vitest";
import { buildCustomServerEnv, McpHub } from "../src/mcp/client.ts";
import { TOOL_NAME_ALIASES, normalizeToolName } from "../src/mcp/modules.ts";

/** 轮询等待直至判定成立（MCP 事件异步：child close → onclose 有传播延迟） */
async function pollUntil<T>(probe: () => T | null, waitMs: number): Promise<T | null> {
  const deadline = Date.now() + waitMs;
  for (;;) {
    const hit = probe();
    if (hit !== null) return hit;
    if (Date.now() > deadline) return null;
    await new Promise((r) => setTimeout(r, 50));
  }
}

const HERE = import.meta.dirname;
const fakeServer = path.resolve(HERE, "helpers/fake-mcp-server.mjs");
const goodyboxFake = path.resolve(HERE, "helpers/fake-goodybox-server.mjs");
const contract = JSON.parse(
  readFileSync(path.resolve(HERE, "helpers/goodybox-tools.json"), "utf8"),
) as {
  tools: Array<{ name: string; safe: boolean; args: Record<string, string> }>;
};
const names = contract.tools.map((t) => t.name);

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

  // goodybox-cli 切换后的常态：spec 空集（无自定义 server）→ 工具面/快照皆空，
  // reconcile/stop 照常收口不抛——loop 工具面只剩内置围栏五件也能正常装配
  it("零 server 空集：allTools/snapshot 为空，reconcile+stop 不抛", async () => {
    const hub = new McpHub();
    await hub.reconcile([]);
    expect(hub.allTools()).toEqual([]);
    expect(hub.snapshot()).toEqual([]);
    await hub.stop();
    expect(hub.allTools()).toEqual([]);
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

  // 工单批3-3：子进程死亡感知——杀掉 stdio server 后 snapshot 落 failed
  //（不再假报 connected、工具面即时清空），持有旧工具句柄调用因连接已死
  // 报错并触发一次补拉，轮询至重新 connected（防永久失联）
  it("杀 server 子进程 → snapshot 落 failed；旧句柄调用触发补拉重连", async () => {
    const hub = new McpHub();
    const spec = { key: "echo", kind: "user" as const, title: "echo", command: execPath, args: [fakeServer], enabled: true };
    await hub.reconcile([spec]);
    expect(hub.snapshot()[0]).toMatchObject({ key: "echo", status: "connected" });
    const staleTools = hub.allTools(); // 死前抓句柄（死亡后 allTools 清空）
    // pid 取自 Hub 私有 conns（测试基建内部通道，仅此用；SDK transport 持有子进程）
    type HubInternals = { conns: Map<string, { transport: { pid: number } }> };
    const pid = (hub as unknown as HubInternals).conns.get("echo")!.transport.pid;
    process.kill(pid);
    // 死亡感知异步（child 'close' → onclose），允许轮询等待 2s
    const failed = await pollUntil(() => {
      const s = hub.snapshot()[0]!;
      return s.status === "failed" ? s : null;
    }, 2000);
    expect(failed, "杀进程后 2s 内 snapshot 应落 failed").not.toBeNull();
    expect(failed!.error).toContain("已退出");
    expect(hub.allTools()).toHaveLength(0);

    // 补拉闭环：旧句柄调用（send 抛 Not connected）→ 错误文本 + 一次 revive
    const out = await staleTools[0]!.execute(JSON.stringify({ text: "hi" }));
    expect(out.startsWith("错误：")).toBe(true);
    const reconnected = await pollUntil(() => (hub.snapshot()[0]!.status === "connected" ? true : null), 8000);
    expect(reconnected, "补拉后应重新 connected").toBe(true);
    expect(hub.allTools()).toHaveLength(2);
    expect(await hub.allTools()[0]!.execute(JSON.stringify({ text: "back" }))).toBe("echo:back");
    await hub.stop();
  }, 20000);
});

// ---- 自定义 server 环境白名单（工单批3-4；批2 追加七枚身份键）：父环境机密不外泄 ----
describe("buildCustomServerEnv 白名单矩阵", () => {
  /** 模拟父环境：含三家机密 + 白名单全集（含批2 身份键） + 大小写混排 */
  const parent = {
    DEEPSEEK_API_KEY: "sk-deepseek-secret",
    GLM_API_KEY: "glm-secret",
    ANTHROPIC_API_KEY: "sk-ant-secret",
    PATH: "C:\\Windows\\system32",
    SystemRoot: "C:\\WINDOWS",
    SystemDrive: "C:",
    TEMP: "C:\\Users\\u\\AppData\\Local\\Temp",
    TMP: "C:\\Users\\u\\AppData\\Local\\Temp",
    PATHEXT: ".COM;.EXE",
    COMSPEC: "C:\\Windows\\system32\\cmd.exe",
    USERPROFILE: "C:\\Users\\u",
    HOMEDRIVE: "C:",
    HOMEPATH: "\\Users\\u",
    LOCALAPPDATA: "C:\\Users\\u\\AppData\\Local",
    APPDATA: "C:\\Users\\u\\AppData\\Roaming",
    PROGRAMFILES: "C:\\Program Files",
    PROGRAMDATA: "C:\\ProgramData",
  };

  it("父环境含 API_KEY 机密 → 结果不含任何 *API_KEY 键", () => {
    const env = buildCustomServerEnv({}, parent);
    for (const key of Object.keys(env)) {
      expect(key.toUpperCase().includes("API_KEY"), `${key} 不应外泄`).toBe(false);
    }
    expect(Object.keys(env)).toHaveLength(14); // 恰好白名单全集（七系统键 + 批2 七身份键）
  });

  it("白名单键透传（值原样）；白名单外父键不带", () => {
    const env = buildCustomServerEnv({}, parent);
    expect(env.PATH).toBe("C:\\Windows\\system32");
    expect(env.SystemRoot).toBe("C:\\WINDOWS");
    expect(env.COMSPEC).toBe("C:\\Windows\\system32\\cmd.exe");
    expect(env.TEMP).toBe("C:\\Users\\u\\AppData\\Local\\Temp");
  });

  it("批2 追加七枚身份键放行（值原样）；机密类变量仍拒", () => {
    const env = buildCustomServerEnv({ env: { OPENAI_API_KEY: "sk-leak-attempt" } }, parent);
    expect(env.USERPROFILE).toBe("C:\\Users\\u");
    expect(env.HOMEDRIVE).toBe("C:");
    expect(env.HOMEPATH).toBe("\\Users\\u");
    expect(env.LOCALAPPDATA).toBe("C:\\Users\\u\\AppData\\Local");
    expect(env.APPDATA).toBe("C:\\Users\\u\\AppData\\Roaming");
    expect(env.PROGRAMFILES).toBe("C:\\Program Files");
    expect(env.PROGRAMDATA).toBe("C:\\ProgramData");
    // 机密类绝不放行：白名单外父键不带（凭据只许走 spec.env 私有通道，此处仅证父环境隔离）
    expect(buildCustomServerEnv({}, { ...parent, OPENAI_API_KEY: "sk-openai-secret" }).OPENAI_API_KEY).toBeUndefined();
    expect(env.OPENAI_API_KEY).toBe("sk-leak-attempt"); // spec.env 覆盖合并语义不变
  });

  it("spec.env 覆盖合并（可加新键、可覆盖白名单键）", () => {
    const env = buildCustomServerEnv({ env: { MY_SERVER_TOKEN: "t1", PATH: "D:\\tools" } }, parent);
    expect(env.MY_SERVER_TOKEN).toBe("t1");
    expect(env.PATH).toBe("D:\\tools"); // spec.env 覆盖白名单值
  });

  it("白名单键父环境缺失则不带（不硬造空值）；键匹配大小写不敏感", () => {
    const env = buildCustomServerEnv({}, { path: "C:\\p", TMP: "C:\\t" });
    expect(env.path).toBe("C:\\p"); // 原样键名回填（Windows 习惯大小写混用）
    expect(env.SystemRoot).toBeUndefined(); // 缺失不硬造
    expect(env.TMP).toBe("C:\\t");
  });

  it("spec.env 为空/缺省时仍返回白名单集（不再整体继承父环境）", () => {
    expect(Object.keys(buildCustomServerEnv({}, parent))).toHaveLength(14);
    expect(Object.keys(buildCustomServerEnv({ env: undefined }, parent))).toHaveLength(14);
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

// ---- 别名归一（T-120 改名兼容；goodybox-cli 切换后不再与 C++ 目录镜像对账，
// 防漂移只保留 TS 别名 ↔ 契约清单一致性）----
describe("工具名别名归一", () => {
  it("TOOL_NAME_ALIASES 目标都在契约清单内、旧名不在；归一幂等", () => {
    for (const [oldName, newName] of Object.entries(TOOL_NAME_ALIASES)) {
      expect(names, `${oldName} → ${newName} 应在契约清单`).toContain(newName);
      expect(names, `${oldName} 旧名应已从契约改名`).not.toContain(oldName);
      expect(normalizeToolName(oldName), oldName).toBe(newName);
      expect(normalizeToolName(newName), newName).toBe(newName); // 幂等：新名原样返回
    }
  });
});
