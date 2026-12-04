// 压缩 v1 用例：触发线数学/落盘轮真实写文件/浓缩 checkpoint/基线重置
import { mkdtemp, readFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import {
  Compactor,
  promptTokenLimit,
  SAVE_PROMPT,
} from "../src/compaction/compaction.ts";
import { AgentLoop, type RunEvent } from "../src/loop/loop.ts";
import { createFsTool } from "../src/tools/fs.ts";
import type { ChatMessage, ChatProvider, ToolSpec, TurnResult, Usage } from "../src/provider/types.ts";

/** 脚本化假 provider：按序回放 TurnResult，记录每次收到的消息 */
class ScriptedProvider implements ChatProvider {
  script: TurnResult[];
  calls: ChatMessage[][] = [];
  constructor(script: TurnResult[]) {
    this.script = script;
  }
  async turn(messages: ChatMessage[]): Promise<TurnResult> {
    this.calls.push([...messages]);
    return this.script.shift()!;
  }
}

function turn(partial: { message: TurnResult["message"] }): TurnResult {
  return { finishReason: "stop", usage: { promptTokens: 1, completionTokens: 1 }, ...partial };
}

const sys = (content: string): ChatMessage => ({ role: "system", content });
const user = (content: string): ChatMessage => ({ role: "user", content });
const assistant = (
  content: string | null,
  toolCalls?: ChatMessage["tool_calls"],
): ChatMessage => ({
  role: "assistant",
  content,
  ...(toolCalls ? { tool_calls: toolCalls } : {}),
});

describe("promptTokenLimit 触发线", () => {
  it("0.8×(窗口−余量−输出保留)，下限 4096", () => {
    const cfg = { contextTokens: 131072 };
    const limit = promptTokenLimit({
      contextTokens: 131072,
      thresholdRatio: 0.8,
      retainRatio: 0.16,
      headroomTokens: 65536,
      outputReserveTokens: 8192,
    });
    expect(limit).toBe(Math.floor(0.8 * (131072 - 65536 - 8192)));
    expect(
      promptTokenLimit({
        contextTokens: 8192,
        thresholdRatio: 0.8,
        retainRatio: 0.16,
        headroomTokens: 65536,
        outputReserveTokens: 8192,
      }),
    ).toBe(4096); // 负可用面钳下限
  });
});

describe("Compactor.compact", () => {  it("落盘轮真实写 memory 文件，老段浓缩为 checkpoint，近段保留", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-comp-"));
    const fsTool = createFsTool(home);
    const provider = new ScriptedProvider([
      // 落盘轮：模型调 fs 写 memory，然后收口
      turn({
        message: {
          role: "assistant",
          content: null,
          tool_calls: [
            {
              id: "c1",
              type: "function",
              function: {
                name: "fs",
                arguments: JSON.stringify({
                  action: "write_file",
                  path: "memory/MEMORY.md",
                  content: "当前任务：X 进行中",
                }),
              },
            },
          ],
        },
      }),
      turn({ message: assistant("已保存") }),
      // 浓缩轮
      turn({ message: assistant("摘要：完成了 A 与 B，待办 C。") }),
    ]);
    const compactor = new Compactor({ contextTokens: 131072 }, [fsTool]);

    const messages: ChatMessage[] = [
      sys("系统提示词"),
      ...Array.from({ length: 10 }, (_, i) => user(`历史消息 ${i + 1}`)),
      user("最新请求"),
    ];
    const result = await compactor.compact(messages, provider);

    // 落盘轮真实生效（fs 围栏内文件落盘）
    expect(await readFile(path.join(home, "memory", "MEMORY.md"), "utf8")).toContain(
      "当前任务：X 进行中",
    );
    // 落盘轮的对话以 SAVE_PROMPT 收尾
    expect(provider.calls[0].at(-1)!.content).toBe(SAVE_PROMPT);
    // 基线 = system 保留 + checkpoint + 近期保留（16% 向下取整→下限 4）
    expect(result.messages).toHaveLength(1 + 1 + 4);
    expect(result.messages[0].role).toBe("system");
    expect(result.messages[1].content).toContain("摘要：完成了 A 与 B");
    expect(result.messages[1].content).toContain("上下文压缩点");
    expect(result.droppedCount).toBe(7);
    // 落盘轮消息不进入基线（浓缩簿记不入会话流）
    expect(result.messages.at(-1)!.content).toBe("最新请求");
  });

  it("老段为空时只跳过浓缩不炸", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-comp-"));
    const provider = new ScriptedProvider([]);
    const compactor = new Compactor({}, [createFsTool(home)]);
    const result = await compactor.compact([user("唯一一条")], provider);
    expect(result.droppedCount).toBe(0);
    expect(result.messages).toHaveLength(1);
  });

  // 工单批3-7：压缩轮限时——永挂卡流的 provider（仅在 abort 时按 fetch 口径
  // 拒绝）被 AbortSignal.timeout 掐断，压缩串行链不再被无限挂住
  it("provider 卡流挂死 → 轮超时限时失败（真短超时）", async () => {
    class HangingProvider implements ChatProvider {
      calls = 0;
      turn(
        _messages: ChatMessage[],
        _tools: ToolSpec[],
        _onDelta?: (text: string) => void,
        signal?: AbortSignal,
      ): Promise<TurnResult> {
        this.calls++;
        return new Promise<TurnResult>((_resolve, reject) => {
          signal?.addEventListener(
            "abort",
            () => reject(signal.reason ?? new Error("aborted")),
            { once: true },
          );
        });
      }
    }
    const home = await mkdtemp(path.join(tmpdir(), "gah-comp-"));
    const provider = new HangingProvider();
    const compactor = new Compactor({ turnTimeoutMs: 120 }, [createFsTool(home)]);
    const messages: ChatMessage[] = [
      sys("系统提示词"),
      ...Array.from({ length: 10 }, (_, i) => user(`历史消息 ${i + 1}`)),
    ];
    const t0 = Date.now();
    // 落盘轮第一轮 provider.turn 即永挂 → 120ms 轮超时掐断并上抛
    await expect(compactor.compact(messages, provider)).rejects.toThrow();
    const elapsed = Date.now() - t0;
    expect(provider.calls).toBe(1); // 卡在第一轮，无重试不推进
    expect(elapsed, "应在秒级内限时失败（真超时 120ms + 余量）").toBeLessThan(5000);
  }, 15000);
});

describe("systemPrompt 装配（M0 断线修复回归）", () => {
  it("每轮装配在最前且不计入 newMessages", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-sys-"));
    const provider = new ScriptedProvider([
      turn({ message: assistant(null, [
        {
          id: "c1",
          type: "function",
          function: { name: "fs", arguments: JSON.stringify({ action: "list_dir", path: "." }) },
        },
      ]) }),
      turn({ message: assistant("完成") }),
    ]);
    const events: RunEvent[] = [];
    const loop = new AgentLoop(provider, [createFsTool(home)], {
      systemPrompt: "你是管家。",
      onEvent: (e) => events.push(e),
    });
    const outcome = await loop.run([user("旧消息")], "新指令", "r");
    // 第一轮调用：system 在最前
    expect(provider.calls[0][0]).toEqual({ role: "system", content: "你是管家。" });
    expect(provider.calls[0][1]).toEqual({ role: "user", content: "旧消息" });
    // 第二轮调用仍带 system 前缀
    expect(provider.calls[1][0].role).toBe("system");
    // newMessages 不含 system 前缀
    expect(outcome.newMessages[0].role).toBe("user");
    expect(outcome.newMessages[0].content).toBe("新指令");
  });
});
