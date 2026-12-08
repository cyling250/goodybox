// loop 用例：回合推进/并行工具/事件序列/回合上限/轮次超时（provider 用假实现）
import { mkdtemp, readFile, readdir } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { AgentLoop, LoopError, type RunEvent, type Tool } from "../src/loop/loop.ts";
import { createFsTool } from "../src/tools/fs.ts";
import type { ChatMessage, ChatProvider, TurnResult, Usage } from "../src/provider/types.ts";

class FakeProvider implements ChatProvider {
  script: TurnResult[];
  calls: ChatMessage[][] = [];
  hangOnSignal = false;
  constructor(script: TurnResult[]) {
    this.script = script;
  }
  async turn(
    messages: ChatMessage[],
    _tools: unknown,
    _onDelta?: (t: string) => void,
    signal?: AbortSignal,
  ): Promise<TurnResult> {
    this.calls.push([...messages]); // 快照拷贝——working 数组跨回合原地追加
    if (this.hangOnSignal) {
      return new Promise<TurnResult>((_, reject) => {
        signal?.addEventListener("abort", () => reject(new Error("aborted")));
      });
    }
    return this.script.shift()!;
  }
}

function turn(
  partial: Partial<TurnResult> & { message: TurnResult["message"] },
  usage?: Usage,
): TurnResult {
  return {
    finishReason: "stop",
    usage: usage ?? { promptTokens: 1, completionTokens: 1 },
    ...partial,
  };
}

function assistant(content: string | null, toolCalls?: TurnResult["message"]["tool_calls"]) {
  return turn({
    message: { role: "assistant", content, ...(toolCalls ? { tool_calls: toolCalls } : {}) },
    finishReason: toolCalls ? "tool_calls" : "stop",
  });
}

const tmpRoot = async (): Promise<string> => {
  const { mkdtemp } = await import("node:fs/promises");
  const { tmpdir } = await import("node:os");
  const path = await import("node:path");
  return mkdtemp(path.join(tmpdir(), "gah-loop-"));
};

describe("AgentLoop", () => {
  it("工具回合 → 结果回填 → 终答：消息序列与磁盘副作用正确", async () => {
    const root = await tmpRoot();
    const fsTool = createFsTool(root);
    const provider = new FakeProvider([
      assistant(null, [
        { id: "c1", type: "function", function: { name: "fs", arguments: JSON.stringify({ action: "write_file", path: "notes/a.md", content: "hello" }) } },
        { id: "c2", type: "function", function: { name: "fs", arguments: JSON.stringify({ action: "write_file", path: "notes/b.md", content: "world" }) } },
      ]),
      assistant("两份笔记已写好"),
    ]);
    const events: RunEvent[] = [];
    const loop = new AgentLoop(provider, [fsTool], { onEvent: (e) => events.push(e) });

    const outcome = await loop.run([{ role: "system", content: "sys" }], "记两笔", "run-1");

    expect(outcome.reply).toBe("两份笔记已写好");
    expect(outcome.turns).toBe(2);
    expect(outcome.usage.promptTokens).toBe(2);
    const roles = outcome.newMessages.map((m) => m.role);
    expect(roles).toEqual(["user", "assistant", "tool", "tool", "assistant"]);
    // 并行工具各自回填 tool_call_id
    expect(outcome.newMessages[1].tool_call_id).toBeUndefined();
    expect(outcome.newMessages[2].tool_call_id).toBe("c1");
    expect(outcome.newMessages[3].tool_call_id).toBe("c2");
    const { readFile } = await import("node:fs/promises");
    const path = await import("node:path");
    expect(await readFile(path.join(root, "notes/a.md"), "utf8")).toBe("hello");
    // 事件序列
    const types = events.map((e) => e.type);
    expect(types[0]).toBe("run-started");
    expect(types).toContain("tool-call");
    expect(types).toContain("tool-result");
    expect(types[types.length - 1]).toBe("run-finished");
    // 第二轮调用时消息历史含第一轮的 tool 结果
    const secondCall = provider.calls[1];
    expect(secondCall.at(-1)!.role).toBe("tool");
  });

  it("未知工具名回错误文本给模型自纠", async () => {
    const root = await tmpRoot();
    const provider = new FakeProvider([
      assistant(null, [{ id: "c1", type: "function", function: { name: "nope", arguments: "{}" } }]),
      assistant("好"),
    ]);
    const loop = new AgentLoop(provider, [createFsTool(root)]);
    const outcome = await loop.run([], "x", "run-2");
    const toolMsg = outcome.newMessages.find((m) => m.role === "tool");
    expect(toolMsg?.content).toContain("未知工具 nope");
  });

  it("超过回合上限抛 LoopError 并发 run-error", async () => {
    const root = await tmpRoot();
    const forever = () =>
      assistant(null, [{ id: "c", type: "function", function: { name: "fs", arguments: '{"action":"list_dir","path":"."}' } }]);
    const provider = new FakeProvider([forever(), forever()]);
    const events: RunEvent[] = [];
    const loop = new AgentLoop(provider, [createFsTool(root)], { maxTurns: 2, onEvent: (e) => events.push(e) });
    await expect(loop.run([], "x", "run-3")).rejects.toBeInstanceOf(LoopError);
    expect(events.some((e) => e.type === "run-error")).toBe(true);
  });

  it("轮次超时中止挂起的模型调用", async () => {
    const root = await tmpRoot();
    const provider = new FakeProvider([]);
    provider.hangOnSignal = true;
    const loop = new AgentLoop(provider, [createFsTool(root)], { turnTimeoutMs: 50 });
    await expect(loop.run([], "x", "run-4")).rejects.toThrow(LoopError);
  });
});

// ---- toolEnabled 钩子（工单批1-4）：禁用工具不进模型工具面；模型点名
// 调用已禁用工具以文本回告（不执行，模型可自纠改道）----

function fakeTool(name: string, onExecute?: () => void): Tool {
  return {
    spec: { name, description: "fake", parameters: { type: "object" } },
    execute: async () => {
      onExecute?.();
      return "ok";
    },
  };
}

describe("toolEnabled 钩子（T-115 工具开关）", () => {
  it("specs() 不含已禁用工具（启用时含）", () => {
    const provider = new FakeProvider([]);
    const filtered = new AgentLoop(provider, [fakeTool("fs"), fakeTool("grep")], {
      toolEnabled: (name) => name !== "fs",
    });
    expect(filtered.specs().map((s) => s.name)).toEqual(["grep"]);
    const open = new AgentLoop(provider, [fakeTool("fs")], { toolEnabled: () => true });
    expect(open.specs().map((s) => s.name)).toEqual(["fs"]);
  });

  it("模型点名已禁用工具：不执行，回「已被用户禁用」文本供自纠", async () => {
    let executed = 0;
    const spy = fakeTool("fs", () => executed++);
    const provider = new FakeProvider([
      assistant(null, [{ id: "c1", type: "function", function: { name: "fs", arguments: "{}" } }]),
      assistant("改道完成"),
    ]);
    const events: RunEvent[] = [];
    const loop = new AgentLoop(provider, [spy], {
      toolEnabled: (name) => name !== "fs",
      onEvent: (e) => events.push(e),
    });
    const outcome = await loop.run([], "用 fs 干活", "run-5");
    expect(executed).toBe(0); // 未执行
    const toolMsg = outcome.newMessages.find((m) => m.role === "tool");
    expect(toolMsg?.content).toBe("错误：工具 fs 已被用户禁用，请改用其它方式完成");
    expect(outcome.reply).toBe("改道完成"); // 模型看到回告后下一轮收尾
    const resultEvt = events.find((e) => e.type === "tool-result");
    expect((resultEvt?.data as { result: string }).result).toContain("已被用户禁用");
  });
});

// ---- 批3 追加（T-128）：tool-call 事件先发后执行（T-114「工作流时间线全量可见」）。
// 工具执行期间事件流不再静默——长 shell 命令在 /run-events 时间线上
// 「正在执行什么」即时可见；成功路径每次调用恰 1 条 call + 1 条 result
//（obs 统计按事件条数结算，时序变化不动计数——本用例锁定该口径）。----
describe("tool-call 事件先发后执行（T-128 批3）", () => {
  it("工具执行期间 tool-call 已全部可见且无 tool-result；完成后每调用恰 1 call + 1 result，call 先于 result", async () => {
    const provider = new FakeProvider([
      assistant(null, [
        { id: "c1", type: "function", function: { name: "slow", arguments: '{"n":1}' } },
        { id: "c2", type: "function", function: { name: "slow", arguments: '{"n":2}' } },
      ]),
      assistant("干完了"),
    ]);
    let release!: () => void;
    const gate = new Promise<void>((r) => {
      release = r;
    });
    let entered = 0;
    const slowTool: Tool = {
      spec: { name: "slow", description: "fake slow tool", parameters: { type: "object" } },
      execute: async (argsText: string) => {
        entered++;
        await gate; // 卡住不放行——模拟 60s shell 执行中
        return `done-${(JSON.parse(argsText) as { n: number }).n}`;
      },
    };
    const events: RunEvent[] = [];
    const loop = new AgentLoop(provider, [slowTool], { onEvent: (e) => events.push(e) });
    const runPromise = loop.run([], "干活", "run-batch3");

    // 等两个工具都已开跑（emit 同步先于 executeToolCalls 进入执行）
    while (entered < 2) await new Promise((r) => setTimeout(r, 5));
    // 工具执行中：tool-call 已全部发出（先发后执行），tool-result 一条没有
    expect(events.filter((e) => e.type === "tool-call")).toHaveLength(2);
    expect(events.some((e) => e.type === "tool-result")).toBe(false);

    release();
    await runPromise;
    const calls = events.filter((e) => e.type === "tool-call");
    const results = events.filter((e) => e.type === "tool-result");
    expect(calls).toHaveLength(2); // 每次调用恰 1 条 call 事件
    expect(results).toHaveLength(2); // 成功时每调用恰 1 条 result 事件
    // 载荷字段与改法前一致：call={turn,name,arguments}、result={turn,name,result}
    expect(calls[0].data).toEqual({ turn: 1, name: "slow", arguments: '{"n":1}' });
    expect(calls[1].data).toEqual({ turn: 1, name: "slow", arguments: '{"n":2}' });
    expect(results[0].data).toEqual({ turn: 1, name: "slow", result: "done-1" });
    expect(results[1].data).toEqual({ turn: 1, name: "slow", result: "done-2" });
    // 时间线顺序：首个 call 事件先于首个 result 事件
    expect(events.findIndex((e) => e.type === "tool-call"))
      .toBeLessThan(events.findIndex((e) => e.type === "tool-result"));
  });
});

// ---- 主动闸（T-127 批 1-4 toolResultCapChars）：大结果不进上下文 ----

function sizedTool(chars: number, ch = "X"): Tool {
  return {
    spec: { name: "big", description: "fake", parameters: { type: "object" } },
    execute: async () => ch.repeat(chars),
  };
}

describe("主动闸（批 1-4 toolResultCapChars）", () => {
  it(">8K 工具结果：模型只见 stub、全文落盘 spill/、发 proactive spill 事件", async () => {
    const spillDir = await mkdtemp(path.join(tmpdir(), "gah-gate-"));
    const provider = new FakeProvider([
      assistant(null, [{ id: "c1", type: "function", function: { name: "big", arguments: "{}" } }]),
      assistant("已读摘要"),
    ]);
    const events: RunEvent[] = [];
    const loop = new AgentLoop(provider, [sizedTool(20_000)], {
      spillDir,
      onEvent: (e) => events.push(e),
    });
    const outcome = await loop.run([], "查大文件", "run-gate");

    const toolMsg = outcome.newMessages.find((m) => m.role === "tool")!;
    expect(toolMsg.content).toContain("已落盘 spill/gate-");
    expect(toolMsg.content).toContain("start_line/max_lines 分段读取");
    expect(toolMsg.content!.length, "模型侧只见 stub 不是全文").toBeLessThan(3000);
    // 全文在 spill 文件里
    const files = await readdir(spillDir);
    const gateFile = files.find((f) => f.startsWith("gate-"));
    expect(gateFile).toBeTruthy();
    const full = await readFile(path.join(spillDir, gateFile!), "utf8");
    expect(full).toHaveLength(20_000);
    // 事件：proactive spill + tool-result 携带闸后内容（网页所见=模型所见）
    const spillEvt = events.find((e) => e.type === "spill");
    expect((spillEvt?.data as { proactive?: boolean }).proactive).toBe(true);
    const resultEvt = events.find((e) => e.type === "tool-result");
    expect((resultEvt?.data as { result: string }).result).toBe(toolMsg.content);
  });

  it("落盘失败（无 spillDir）降级硬截断到阈值，不原样放行", async () => {
    const provider = new FakeProvider([
      assistant(null, [{ id: "c1", type: "function", function: { name: "big", arguments: "{}" } }]),
      assistant("好"),
    ]);
    const loop = new AgentLoop(provider, [sizedTool(500, "Y")], { toolResultCapChars: 100 });
    const outcome = await loop.run([], "x", "run-gate2");
    const toolMsg = outcome.newMessages.find((m) => m.role === "tool")!;
    expect(toolMsg.content!.startsWith("Y".repeat(100))).toBe(true);
    expect(toolMsg.content).toContain("硬截断");
    expect(toolMsg.content!.length, "截断到阈值而非全文").toBeLessThan(200);
  });

  it("阈值内原样返回；toolResultCapChars=0 关闸", async () => {
    const provider = new FakeProvider([
      assistant(null, [{ id: "c1", type: "function", function: { name: "big", arguments: "{}" } }]),
      assistant("好"),
    ]);
    const events: RunEvent[] = [];
    const loop = new AgentLoop(provider, [sizedTool(50, "Z")], {
      toolResultCapChars: 0,
      onEvent: (e) => events.push(e),
    });
    const outcome = await loop.run([], "x", "run-gate3");
    const toolMsg = outcome.newMessages.find((m) => m.role === "tool")!;
    expect(toolMsg.content).toBe("Z".repeat(50));
    expect(events.some((e) => e.type === "spill")).toBe(false);
  });
});

describe("lastPromptTokens（批 1-5：末轮真实用量）", () => {
  it("取末轮 promptTokens；usage 仍为整轮累计", async () => {
    const provider = new FakeProvider([
      {
        finishReason: "tool_calls",
        usage: { promptTokens: 10, completionTokens: 5 },
        message: { role: "assistant", content: null, tool_calls: [
          { id: "c1", type: "function", function: { name: "fs", arguments: '{"action":"list_dir","path":"."}' } },
        ] },
      },
      { finishReason: "stop", usage: { promptTokens: 500, completionTokens: 9 }, message: { role: "assistant", content: "完" } },
    ]);
    const root = await tmpRoot();
    const loop = new AgentLoop(provider, [createFsTool(root)]);
    const outcome = await loop.run([], "x", "run-lpt");
    expect(outcome.lastPromptTokens).toBe(500);
    expect(outcome.usage.promptTokens).toBe(510);
    expect(outcome.usage.completionTokens).toBe(14);
  });
});
