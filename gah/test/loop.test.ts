// loop 用例：回合推进/并行工具/事件序列/回合上限/轮次超时（provider 用假实现）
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
