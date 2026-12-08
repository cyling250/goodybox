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
      // 落盘轮（批 1-5 起 1 轮封顶）：模型调 fs 写 memory——写完即收，
      // 下一轮就是浓缩轮（旧 4 轮口径的「已保存」收尾轮已不存在）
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

  // ---- T-127 批 1-5：落盘轮限 1 轮 / system 前缀 / 用量回调 ----

  it("落盘轮限 1 轮、以本次 run 的 system 提示开头、onUsage 两轮回报", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-comp-"));
    const fsTool = createFsTool(home);
    const provider = new ScriptedProvider([
      // 落盘轮（1 轮封顶）：模型调 fs 写 memory——旧口径会再给它 3 轮重写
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
                  path: "memory/state.md",
                  content: "续命状态",
                }),
              },
            },
          ],
        },
      }),
      turn({ message: assistant("摘要正文") }),
    ]);
    const compactor = new Compactor({ contextTokens: 131072 }, [fsTool]);
    const usages: Array<{ kind: string; usage: Usage }> = [];
    const messages: ChatMessage[] = [
      sys("上次压缩时的陈旧 system"),
      ...Array.from({ length: 10 }, (_, i) => user(`历史消息 ${i + 1}`)),
    ];
    const result = await compactor.compact(messages, provider, {
      systemPrompt: "本次 run 的 system 提示",
      onUsage: (kind, usage) => usages.push({ kind, usage }),
    });

    expect(provider.calls, "落盘 1 轮 + 浓缩 1 轮 = 共 2 次（4 轮时代会是 5 次）").toHaveLength(2);
    // 落盘轮对话以本次 run 的 system 提示开头（字节级同串吃整单元缓存），
    // messages 自带的陈旧前缀被替换
    expect(provider.calls[0][0]).toEqual({ role: "system", content: "本次 run 的 system 提示" });
    // 基线同样带新前缀
    expect(result.messages[0]).toEqual({ role: "system", content: "本次 run 的 system 提示" });
    // fs 真实写入仍生效
    expect(await readFile(path.join(home, "memory", "state.md"), "utf8")).toBe("续命状态");
    // onUsage：save 轮与浓缩轮分开回报
    expect(usages.map((u) => u.kind)).toEqual(["compact-save", "compact-summary"]);
    expect(usages[0].usage).toEqual({ promptTokens: 1, completionTokens: 1 });
    expect(usages[1].usage).toEqual({ promptTokens: 1, completionTokens: 1 });
  });

  it("序列化总量上限：老段超 60K 时省略最早的并标注，浓缩输入不再无界", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-comp-"));
    const provider = new ScriptedProvider([
      turn({ message: assistant("已保存") }),
      turn({ message: assistant("摘要") }),
    ]);
    const compactor = new Compactor({}, [createFsTool(home)]);
    // 100 条 × ~2K：单条被 MSG_SERIALIZE_CAP 压到 ~1.2K 后总量仍约 100K，
    // 远超 60K 上限——老段（100−16 保留）必须在浓缩前省略 earliest
    const big = Array.from({ length: 100 }, (_, i) => user(`长消息${i}：${"长".repeat(2000)}`));
    await compactor.compact([sys("s"), ...big], provider);

    const summaryInput = provider.calls[1][0].content!;
    expect(summaryInput.length, "浓缩输入被总量上限压住").toBeLessThan(62_000);
    expect(summaryInput).toContain("已省略");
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
