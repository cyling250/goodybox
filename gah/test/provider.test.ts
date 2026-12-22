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

  it("缓存三分解析（批 3）：prompt_cache_* 映射进 Usage；缺失字段不出现", async () => {
    const withCache = await start([
      {
        sse: [
          sseFrame({ choices: [{ delta: { content: "好" } }] }),
          sseFrame({ choices: [{ delta: {}, finish_reason: "stop" }] }),
          sseFrame({
            choices: [],
            usage: {
              prompt_tokens: 1000,
              completion_tokens: 20,
              prompt_cache_hit_tokens: 800,
              prompt_cache_miss_tokens: 200,
            },
          }),
          "data: [DONE]\n\n",
        ],
      },
    ]);
    const hit = await makeProvider(withCache).turn([{ role: "user", content: "hi" }], []);
    expect(hit.usage).toEqual({
      promptTokens: 1000,
      completionTokens: 20,
      cacheHitTokens: 800,
      cacheMissTokens: 200,
    });

    const noCache = await start([
      {
        sse: [
          sseFrame({ choices: [{ delta: { content: "好" } }] }),
          sseFrame({ choices: [{ delta: {}, finish_reason: "stop" }] }),
          sseFrame({ choices: [], usage: { prompt_tokens: 7, completion_tokens: 2 } }),
          "data: [DONE]\n\n",
        ],
      },
    ]);
    const miss = await makeProvider(noCache).turn([{ role: "user", content: "hi" }], []);
    expect(miss.usage).toEqual({ promptTokens: 7, completionTokens: 2 }); // 缺失容错：无缓存键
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

  // 工单批3-8：轮次 abort 打断重试退避——500 可重试错误落在退避等待期时，
  // abort 立即上抛（不再空等 1s/5s），计时断言亚秒级
  it("abort 中触发重试退避 → 快速抛出（<1s 级）", async () => {
    const server = await start([{ status: 500, body: "boom" }]); // 剧本耗尽后请求仍回 500
    const controller = new AbortController();
    // 默认真实退避（首档 1000ms）：等第一次 500 落定后立刻 abort
    const provider = new OpenAiCompatProvider({
      baseURL: server.baseURL,
      apiKey: "test-key",
      model: "test-model",
      maxRetries: 3,
    });
    const pending = provider.turn([{ role: "user", content: "x" }], [], undefined, controller.signal);
    await new Promise<void>((resolve) => {
      const check = () => {
        if (server.seen.length >= 1) resolve();
        else setTimeout(check, 10);
      };
      check();
    });
    controller.abort();
    const t0 = Date.now();
    await expect(pending).rejects.toThrow();
    const elapsed = Date.now() - t0;
    expect(elapsed, "abort 应即刻打断退避（首档退避 1000ms 为对照线）").toBeLessThan(900);
  });
});

// ---- 思考强度矩阵（工单批1-1：applyThinking 逐商映射 × 开关）----

/** 一轮最小成功响应的 SSE 帧 */
function stopFrames(content: string): string[] {
  return [
    sseFrame({ choices: [{ delta: { content }, finish_reason: "stop" }] }),
    "data: [DONE]\n\n",
  ];
}

describe("思考强度矩阵（applyThinking 逐商映射）", () => {
  /** 跑一轮并返回端点收到的首个请求体 */
  async function firstBody(presetId: string, thinking: string): Promise<Record<string, unknown>> {
    const server = await start([{ sse: stopFrames("好") }]);
    await makeProvider(server, { presetId, thinking }).turn([{ role: "user", content: "x" }], []);
    expect(server.seen).toHaveLength(1);
    return JSON.parse(server.seen[0].body) as Record<string, unknown>;
  }

  it("glm thinking 开 → thinking.type=enabled（不走 reasoning_effort）", async () => {
    const body = await firstBody("glm", "high");
    expect(body.thinking).toEqual({ type: "enabled" });
    expect("reasoning_effort" in body).toBe(false);
  });

  it("glm thinking 关 → thinking.type=disabled（API 现只收两态）", async () => {
    const body = await firstBody("glm", "off");
    expect(body.thinking).toEqual({ type: "disabled" });
  });

  it("deepseek 官方 deepseek-chat + thinking 开 → 模型切 deepseek-reasoner；自定义模型名绝不被劫持", async () => {
    const server1 = await start([{ sse: stopFrames("好") }]);
    await makeProvider(server1, { presetId: "deepseek", model: "deepseek-chat", thinking: "medium" }).turn(
      [{ role: "user", content: "x" }],
      [],
    );
    const body1 = JSON.parse(server1.seen[0].body) as Record<string, unknown>;
    expect(body1.model).toBe("deepseek-reasoner");
    expect("thinking" in body1).toBe(false);
    expect("reasoning_effort" in body1).toBe(false);

    // 第三方中转站/自定义模型名：保持原模型名不劫持，改传标准 reasoning_effort
    const server2 = await start([{ sse: stopFrames("好") }]);
    await makeProvider(server2, { presetId: "deepseek", model: "deepseek-v4.1-flash-fast", thinking: "medium" }).turn(
      [{ role: "user", content: "x" }],
      [],
    );
    const body2 = JSON.parse(server2.seen[0].body) as Record<string, unknown>;
    expect(body2.model).toBe("deepseek-v4.1-flash-fast");
    expect(body2.reasoning_effort).toBe("medium");
  });

  it("deepseek thinking 关 → 模型保持原值、不附加任何思考字段", async () => {
    const body = await firstBody("deepseek", "off");
    expect(body.model).toBe("test-model");
    expect("thinking" in body).toBe(false);
    expect("reasoning_effort" in body).toBe(false);
  });

  it("openai thinking 开 → reasoning_effort 透传强度值", async () => {
    expect((await firstBody("openai", "high")).reasoning_effort).toBe("high");
    expect((await firstBody("openai", "low")).reasoning_effort).toBe("low");
  });

  it("openai thinking 关 → 不附加 reasoning_effort/thinking", async () => {
    const body = await firstBody("openai", "off");
    expect("reasoning_effort" in body).toBe(false);
    expect("thinking" in body).toBe(false);
  });
});

// ---- R5-T05（运行 #5 批 D）追加：可中断退避的确定性构造、sleep reject
// 传播路径、思考/配置访问器（行为口径读 provider.ts:87-159 现状定）。----
describe("可中断退避与访问器（R5-T05）", () => {
  it("退避 sleep 挂起中 abort → turn 立即以 AbortError 拒绝（注入永不自释的 sleepMs，确定性锁）", async () => {
    const server = await start([{ status: 500, body: "boom" }]);
    const controller = new AbortController();
    // 释放句柄经对象持有人装（赋值发生在 promise 执行器回调内，TS 直线流
    // 收窄不到，直接用 let 会把类型收窄成 never）
    const sleeper: { release: (() => void) | null } = { release: null };
    const provider = new OpenAiCompatProvider({
      baseURL: server.baseURL,
      apiKey: "test-key",
      model: "test-model",
      maxRetries: 2,
      // 手法：sleepMs 挂起后永不自释——若 abort 打不断退避，promise 永不落定，
      // 用例将挂到测试超时（无需计时断言即构成确定性失败线）
      sleepMs: () =>
        new Promise<void>((resolve) => {
          sleeper.release = resolve;
        }),
    });
    const pending = provider.turn(
      [{ role: "user", content: "x" }],
      [],
      undefined,
      controller.signal,
    );
    // 等首次 500 落定（此后 turn 进入 backoffSleep → sleepMs 挂起）
    await new Promise<void>((resolve) => {
      const check = (): void => {
        if (server.seen.length >= 1) resolve();
        else setTimeout(check, 10);
      };
      check();
    });
    controller.abort();
    await expect(pending).rejects.toMatchObject({ name: "AbortError" });
    sleeper.release?.(); // 收尾释放挂起 promise（abort 已解除等待，防句柄悬挂）
  });

  it("sleepMs 注入 reject → 异常原样传播出 turn（不入重试环、不被吞）", async () => {
    const server = await start([{ status: 500, body: "boom" }]);
    const provider = new OpenAiCompatProvider({
      baseURL: server.baseURL,
      apiKey: "test-key",
      model: "test-model",
      maxRetries: 2,
      sleepMs: async () => {
        throw new Error("退避注入爆炸");
      },
    });
    await expect(
      provider.turn([{ role: "user", content: "x" }], []),
    ).rejects.toThrow("退避注入爆炸");
    expect(server.seen).toHaveLength(1); // 退避即炸：第二次请求从未发出
  });

  it("setThinking/getThinking 与 updateConfig/getConfig：热切换、热更新、缺省保持", () => {
    const provider = new OpenAiCompatProvider({
      baseURL: "http://127.0.0.1:9/v1/",
      apiKey: "sk-1",
      model: "m1",
      presetId: "glm",
    });
    expect(provider.getThinking()).toBe("off"); // 构造缺省 off
    provider.setThinking("high");
    expect(provider.getThinking()).toBe("high");
    expect(provider.getConfig()).toEqual({
      baseURL: "http://127.0.0.1:9/v1", // 构造期尾斜杠剥离
      apiKey: "sk-1",
      model: "m1",
      presetId: "glm",
      thinking: "high",
    });
    // 热更新：baseURL 尾斜杠剥离、model trim；thinking 不在 updateConfig 面（setThinking 专用）
    provider.updateConfig({
      baseURL: "https://api.example/v1///",
      apiKey: "sk-2",
      model: "  m2  ",
      presetId: "deepseek",
    });
    expect(provider.getConfig()).toEqual({
      baseURL: "https://api.example/v1",
      apiKey: "sk-2",
      model: "m2",
      presetId: "deepseek",
      thinking: "high",
    });
    // 缺省字段 = 保持现值；空白串不更新（trim 后为空即跳过）
    provider.updateConfig({});
    provider.updateConfig({ baseURL: "   ", model: "" });
    expect(provider.getConfig()).toMatchObject({
      baseURL: "https://api.example/v1",
      model: "m2",
      apiKey: "sk-2",
    });
    // apiKey 允许显式清空（typeof string 即写，空串合法）
    provider.updateConfig({ apiKey: "" });
    expect(provider.getConfig().apiKey).toBe("");
  });
});

// ---- 400/422 剥离降级重试（工单批1-2：一次性重发，不入重试环）----

describe("400/422 思考参数剥离降级重试", () => {
  it("glm 首响 400 → 第二次请求剥离 thinking 字段并成功，恰好 2 次尝试", async () => {
    const server = await start([
      { status: 400, body: "unknown field: thinking" },
      { sse: stopFrames("ok") },
    ]);
    const result = await makeProvider(server, { presetId: "glm", thinking: "high" }).turn(
      [{ role: "user", content: "x" }],
      [],
    );
    expect(result.message.content).toBe("ok");
    expect(server.seen).toHaveLength(2); // 剥离重发一次即止，不循环
    expect(JSON.parse(server.seen[0].body).thinking).toEqual({ type: "enabled" });
    expect("thinking" in (JSON.parse(server.seen[1].body) as Record<string, unknown>)).toBe(false);
  });

  it("deepseek 首响 422 或中转站 503 model_not_found → 自动剥离思考参数并回退原模型名成功", async () => {
    const server = await start([
      { status: 422, body: "unprocessable entity" },
      { sse: stopFrames("ok") },
    ]);
    const result = await makeProvider(server, { presetId: "deepseek", model: "deepseek-chat", thinking: "low" }).turn(
      [{ role: "user", content: "x" }],
      [],
    );
    expect(result.message.content).toBe("ok");
    expect(server.seen).toHaveLength(2);
    const first = JSON.parse(server.seen[0].body) as Record<string, unknown>;
    const second = JSON.parse(server.seen[1].body) as Record<string, unknown>;
    expect(first.model).toBe("deepseek-reasoner");
    expect(second.model).toBe("deepseek-chat"); // 模型切回原口径
    expect("thinking" in second).toBe(false);
    expect("reasoning_effort" in second).toBe(false);

    // 中转站返回 503 + model_not_found：同样自动剥离降级重试成功
    const relayServer = await start([
      { status: 503, body: '{"error":{"code":"model_not_found","message":"No available channel for model deepseek-reasoner"}}' },
      { sse: stopFrames("relay-ok") },
    ]);
    const relayRes = await makeProvider(relayServer, {
      presetId: "deepseek",
      model: "deepseek-chat",
      thinking: "medium",
    }).turn([{ role: "user", content: "你好" }], []);
    expect(relayRes.message.content).toBe("relay-ok");
    expect(relayServer.seen).toHaveLength(2);
    expect(JSON.parse(relayServer.seen[1].body).model).toBe("deepseek-chat");
  });
});
