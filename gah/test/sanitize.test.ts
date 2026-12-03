// 净化器用例（P-107）：悬空 tool 摘除/未应答 tool_calls 摘除/正常序列不动/
// 压缩边界不拆配对
import { describe, expect, it } from "vitest";
import { sanitizeToolPairing } from "../src/session/sanitize.ts";
import { Compactor } from "../src/compaction/compaction.ts";
import type { ChatMessage, ChatProvider, TurnResult } from "../src/provider/types.ts";

const sys = (c: string): ChatMessage => ({ role: "system", content: c });
const user = (c: string): ChatMessage => ({ role: "user", content: c });
const assistant = (c: string | null, ids?: string[]): ChatMessage => ({
  role: "assistant",
  content: c,
  ...(ids ? { tool_calls: ids.map((id) => ({ id, type: "function" as const, function: { name: "fs", arguments: "{}" } })) } : {}),
});
const tool = (id: string, c: string): ChatMessage => ({ role: "tool", tool_call_id: id, name: "fs", content: c });

describe("sanitizeToolPairing", () => {
  it("悬空 tool（无前置 tool_calls）被摘除", () => {
    const out = sanitizeToolPairing([user("q"), tool("c1", "孤儿结果"), assistant("答")]);
    expect(out.map((m) => m.role)).toEqual(["user", "assistant"]);
  });

  it("id 不匹配的 tool 摘除；并行调用的多个结果全保留", () => {
    const msgs = [
      user("q"),
      assistant(null, ["c1", "c2"]),
      tool("c1", "结果一"),
      tool("不匹配", "垃圾"),
      tool("c2", "结果二"),
    ];
    const out = sanitizeToolPairing(msgs);
    expect(out.map((m) => m.role)).toEqual(["user", "assistant", "tool", "tool"]);
    const tools = out.filter((m) => m.role === "tool");
    expect(tools.map((t) => t.tool_call_id)).toEqual(["c1", "c2"]);
  });

  it("未应答的 tool_calls 整组摘除并留修复标记（含尾部悬空场景）", () => {
    const out = sanitizeToolPairing([
      user("q"),
      assistant(null, ["c1", "c2"]),
      tool("c1", "只有一"),
      user("下一条"),
    ]);
    // c2 无应答 → 整组摘除，assistant 保留修复标记
    const a = out.find((m) => m.role === "assistant")!;
    expect(a.tool_calls).toBeUndefined();
    expect(a.content).toContain("不完整");
    expect(out.some((m) => m.role === "tool")).toBe(false);
  });

  it("完整配对的正常序列原样保留", () => {
    const msgs = [
      sys("s"),
      user("q"),
      assistant(null, ["c1"]),
      tool("c1", "ok"),
      assistant("done"),
      user("again"),
    ];
    expect(sanitizeToolPairing(msgs)).toEqual(msgs);
  });

  it("压缩边界不拆配对：保留侧以 tool 开头时回退纳入发起方（P-107 回归）", async () => {
    const home = await mkdtempHome();
    const provider: ChatProvider = {
      async turn(): Promise<TurnResult> {
        return {
          message: { role: "assistant", content: "摘要：此前调用过工具" },
          finishReason: "stop",
          usage: { promptTokens: 1, completionTokens: 1 },
        };
      },
    };
    const compactor = new Compactor({ contextTokens: 131072 }, []);
    // 12 条消息，retainCount=max(4, floor(12*0.16))=4 → 原切点恰落在 tool 块中间
    const body: ChatMessage[] = [
      user("历史1"),
      assistant(null, ["c1"]),
      tool("c1", "结果一"),
      assistant("小结"),
      user("历史2"),
      assistant(null, ["c2"]),
      tool("c2", "结果二"),
      assistant(null, ["c3"]),
      tool("c3", "结果三"),
      assistant("过渡"),
      user("历史3"),
      user("最新"),
    ];
    const result = await compactor.compact([sys("sys"), ...body], provider);
    // 基线满足协议不变量：任何 tool 都紧跟声明其 id 的 assistant
    for (let i = 0; i < result.messages.length; i++) {
      const m = result.messages[i]!;
      if (m.role === "tool") {
        const prev = result.messages[i - 1]!;
        expect(prev.role).toBe("assistant");
        expect(prev.tool_calls?.some((c) => c.id === m.tool_call_id)).toBe(true);
      }
    }
  });
});

import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
async function mkdtempHome(): Promise<string> {
  return mkdtemp(path.join(tmpdir(), "gah-san-"));
}
