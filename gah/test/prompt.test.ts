// prompt/config 用例：人格+AGENTS.md+MEMORY.md 装配；配置缺省与覆盖
import { mkdir, mkdtemp, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { loadConfig } from "../src/config/config.ts";
import { buildSystemPrompt, DEFAULT_PERSONA, truncateUtf8Bytes, withClock } from "../src/prompt/prompt.ts";

describe("buildSystemPrompt", () => {
  it("无文件时只出人格", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-prompt-"));
    const prompt = await buildSystemPrompt({ home });
    expect(prompt).toBe(DEFAULT_PERSONA);
  });

  it("system 提示不含当前时刻（批 1-3：时钟挪 user 尾部，前缀字节级稳定）", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-prompt-"));
    await writeFile(path.join(home, "AGENTS.md"), "指令", "utf8");
    const prompt = await buildSystemPrompt({ home });
    expect(prompt).not.toContain("当前时间"); // 分钟一变不再作废整段前缀
    expect(prompt).toContain("工作区指令");
  });

  it("withClock：正文后接空行 + 权威时钟行（P-108 时钟仍在，只是换了位置）", () => {
    const now = new Date(2026, 11, 3, 10, 42); // 2026-12-03 周四
    const text = withClock("归纳活动", now);
    expect(text).toBe(
      "归纳活动\n\n当前时间：2026-12-03（星期四）10:42。涉及「今天/明天/日期」一律以此为准。",
    );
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

// ---- 批 2 追加：AGENTS.md 截断字节口径（有意行为变化）。旧读侧按
// UTF-16 码元数判定，纯 CJK 档 16k 码元（=48KB 字节）会被整档放行进
// 提示词；现与保存侧 Buffer.byteLength 同口径按 UTF-8 字节截断，且切片
// 落在字符边界（不产 U+FFFD）。----
describe("AGENTS.md 截断字节口径（批2）", () => {
  const CAP = 32 * 1024;

  it("纯 CJK 大档（码元数不超、字节数超）按字节截断：≤32KB、无 U+FFFD、带标记", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-prompt-cjk-"));
    // 16_000 个汉字 = 16_000 码元（旧口径不截）但 48_000 字节 > 32KB（新口径截断）
    const cjk = "测".repeat(16_000);
    expect(cjk.length).toBeLessThanOrEqual(CAP); // 旧口径下此档不触发截断
    expect(Buffer.byteLength(cjk, "utf8")).toBeGreaterThan(CAP); // 新口径必须截断
    await writeFile(path.join(home, "AGENTS.md"), cjk, "utf8");
    const prompt = await buildSystemPrompt({ home });
    expect(prompt).toContain("…[已截断]");
    const marker = "# 工作区指令（AGENTS.md）\n\n";
    const start = prompt.indexOf(marker) + marker.length;
    const body = prompt.slice(start, prompt.indexOf("\n…[已截断]", start));
    expect(Buffer.byteLength(body, "utf8")).toBeLessThanOrEqual(CAP);
    expect(prompt.includes("\uFFFD")).toBe(false); // 切片落在字符边界
  });

  it("truncateUtf8Bytes：字符跨上限边界时整字退让（不留半个字符）", () => {
    const s = "a".repeat(CAP - 1) + "漢"; // 漢的 3 字节横跨 32768 边界
    const out = truncateUtf8Bytes(s, CAP);
    expect(Buffer.byteLength(out, "utf8")).toBeLessThanOrEqual(CAP);
    expect(out.includes("\uFFFD")).toBe(false);
    expect(out.endsWith("a")).toBe(true); // 漢整字被退掉，只留 ASCII 段
    expect(truncateUtf8Bytes("短文本", CAP)).toBe("短文本"); // 未超限原样返回
  });
});
