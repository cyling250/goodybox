// prompt/config 用例：人格+AGENTS.md+MEMORY.md 装配；配置缺省与覆盖
import { mkdir, mkdtemp, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { loadConfig } from "../src/config/config.ts";
import { buildSystemPrompt, DEFAULT_PERSONA } from "../src/prompt/prompt.ts";

describe("buildSystemPrompt", () => {
  it("无文件时只出人格", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-prompt-"));
    const prompt = await buildSystemPrompt({ home });
    expect(prompt).toBe(DEFAULT_PERSONA);
  });

  it("now 参数注入当前时刻行（P-108：agent 必须知道今天几号）", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-prompt-"));
    const now = new Date(2026, 11, 3, 10, 42); // 2026-12-03 周四
    const prompt = await buildSystemPrompt({ home, now });
    expect(prompt).toContain("当前时间：2026-12-03（星期四）10:42");
    expect(prompt).toContain("以此为准");
  });

  it("AGENTS.md 与 MEMORY.md 都注入", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-prompt-"));
    await writeFile(path.join(home, "AGENTS.md"), "# 禁令\n工作区外零触碰", "utf8");
    await mkdir(path.join(home, "memory"));
    await writeFile(
      path.join(home, "memory", "MEMORY.md"),
      Array.from({ length: 260 }, (_, i) => `行${i + 1}`).join("\n"),
      "utf8",
    );
    const prompt = await buildSystemPrompt({ home });
    expect(prompt).toContain("工作区外零触碰");
    expect(prompt).toContain("记忆索引");
    expect(prompt).toContain("行200"); // 前 200 行内
    expect(prompt).not.toContain("行201"); // 超预算截断
  });
});

describe("loadConfig", () => {
  it("无配置文件 = DeepSeek 预设全默认", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-config-"));
    const config = await loadConfig(home);
    expect(config.provider.id).toBe("deepseek");
    expect(config.provider.apiKeyEnv).toBe("DEEPSEEK_API_KEY");
    expect(config.gatewayPort).toBe(0);
  });

  it("config.json 覆盖生效（provider 浅合并）", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-config-"));
    await writeFile(
      path.join(home, "config.json"),
      JSON.stringify({ gatewayPort: 9999, maxTurns: 8, provider: { model: "custom-model" } }),
      "utf8",
    );
    const config = await loadConfig(home);
    expect(config.gatewayPort).toBe(9999);
    expect(config.maxTurns).toBe(8);
    expect(config.provider.model).toBe("custom-model");
    expect(config.provider.baseURL).toContain("deepseek"); // 未覆盖项留预设
  });
});
