// provider 用例：SSE 内容增量、tool_calls 跨块累积、usage 捕获、可重试/不可重试分支
import { afterEach, describe, expect, it } from "vitest";
import { OpenAiCompatProvider } from "../src/provider/provider.ts";
import {
  sseFrame,
  startScriptedServer,
  type ScriptedServer,
} from "./helpers/scripted-server.ts";

const servers: ScriptedServer[] = [];

async function start(script: Parameters<typeof startScriptedServer>[0]): Promise<ScriptedServer> {
  const s = await startScriptedServer(script);
  servers.push(s);
  return s;
}

function makeProvider(server: ScriptedServer, extra = {}) {
  return new OpenAiCompatProvider({
    baseURL: server.baseURL,
    apiKey: "test-key",
    model: "test-model",
    sleepMs: async () => {}, // 退避不真等
    ...extra,
  });
}

afterEach(async () => {
  while (servers.length > 0) await servers.pop()!.close();
});

describe("OpenAiCompatProvider", () => {
  it("流式内容增量累积 + usage 捕获 + onDelta 直通", async () => {
    const server = await start([
      {
        sse: [
          sseFrame({ choices: [{ delta: { role: "assistant", content: "你" } }] }),
          sseFrame({ choices: [{ delta: { content: "好" } }] }),
          sseFrame({ choices: [{ delta: {}, finish_reason: "stop" }] }),
          sseFrame({ choices: [], usage: { prompt_tokens: 10, completion_tokens: 5 } }),
          "data: [DONE]\n\n",
        ],
      },
    ]);
    const deltas: string[] = [];
    const result = await makeProvider(server).turn(
      [{ role: "user", content: "hi" }],
      [],
      (t) => deltas.push(t),
    );
    expect(result.message.content).toBe("你好");
    expect(result.finishReason).toBe("stop");
    expect(result.usage).toEqual({ promptTokens: 10, completionTokens: 5 });
    expect(deltas).toEqual(["你", "好"]);
    expect(server.seen[0].auth).toBe("Bearer test-key");
    const body = JSON.parse(server.seen[0].body) as Record<string, unknown>;
    expect(body.model).toBe("test-model");
    expect(body.stream).toBe(true);
  });

  it("tool_calls 跨块按 index 累积成完整调用", async () => {
    const server = await start([
      {
        sse: [
          sseFrame({
            choices: [
              {
                delta: {
                  tool_calls: [
                    { index: 0, id: "call_1", function: { name: "fs", arguments: '{"ac' } },
                  ],
                },
              },
            ],
          }),
          sseFrame({
            choices: [
              {
                delta: {
                  tool_calls: [
                    { index: 0, function: { arguments: 'tion":"read_file","path":"a.md"}' } },
                  ],
                },
              },
            ],
          }),
          sseFrame({ choices: [{ delta: {}, finish_reason: "tool_calls" }] }),
          "data: [DONE]\n\n",
        ],
      },
    ]);
    const result = await makeProvider(server).turn([{ role: "user", content: "读一下" }], []);
    expect(result.finishReason).toBe("tool_calls");
    expect(result.message.tool_calls).toHaveLength(1);
    const call = result.message.tool_calls![0];
    expect(call.id).toBe("call_1");
    expect(call.function.name).toBe("fs");
    expect(JSON.parse(call.function.arguments)).toEqual({
      action: "read_file",
      path: "a.md",
    });
  });

  it("500 自动重试一次成功（退避注入不等待）", async () => {
    const server = await start([
      { status: 500, body: "boom" },
      {
        sse: [
          sseFrame({ choices: [{ delta: { content: "ok" }, finish_reason: "stop" }] }),
          "data: [DONE]\n\n",
        ],
      },
    ]);
    const result = await makeProvider(server, { maxRetries: 2 }).turn(
      [{ role: "user", content: "x" }],
      [],
    );
    expect(result.message.content).toBe("ok");
    expect(server.seen).toHaveLength(2);
  });

  it("401 不可重试直接抛 ProviderError", async () => {
    const server = await start([{ status: 401, body: "unauthorized" }]);
    await expect(
      makeProvider(server, { maxRetries: 3 }).turn([{ role: "user", content: "x" }], []),
    ).rejects.toMatchObject({
      name: "ProviderError",
      status: 401,
      retryable: false,
    });
    expect(server.seen).toHaveLength(1); // 不重试
  });
});
