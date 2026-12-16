// 做梦提示词关键段锁定用例（D3 测试保护网，T-127 批 4）：只断言真实影响
// 行为的关键指令片段（只读约束/逐字证据规则/只写 memory/ 等）——防 prompt
// 漂移，不锁全文
import { describe, expect, it } from "vitest";
import { APPLY_PROMPT, PLAN_PROMPT, applyUserText, planUserText } from "../src/dream/prompts.ts";

describe("dream prompts 关键段锁定", () => {
  it("PLAN_PROMPT：只读约束、逐字证据硬约束与取舍口径在位", () => {
    // 计划阶段只读——防计划轮写文件
    expect(PLAN_PROMPT).toContain("本阶段只读：不要写任何文件");
    // 证据硬约束——代码会逐字核对摘录，对不上的条目被丢弃
    expect(PLAN_PROMPT).toContain("【逐字】摘录");
    expect(PLAN_PROMPT).toContain("代码会逐条核对摘录是否");
    expect(PLAN_PROMPT).toContain("宁可少记，不可错记");
    // 输出形态锁定——计划轮必须只回一个 JSON 代码块
    expect(PLAN_PROMPT).toContain("只输出一个 JSON 代码块");
  });

  it("PLAN_PROMPT：四类条目与归档去向锁定", () => {
    // 计划 schema 四键齐——validatePlan 按键解析，漂移即整轮计划作废
    for (const key of ['"corrected"', '"added"', '"archived"', '"unresolved"']) {
      expect(PLAN_PROMPT).toContain(key);
    }
    // 归档固定去向 memory/archive/；MEMORY.md 索引化口径在计划侧已声明
    expect(PLAN_PROMPT).toContain("memory/archive/");
    expect(PLAN_PROMPT).toContain("MEMORY.md");
  });

  it("APPLY_PROMPT：只写 memory/ 不删除、剪切式归档与 200 行索引约束在位", () => {
    // 执行阶段写入边界——只许写 memory/，且不删除任何内容
    expect(APPLY_PROMPT).toContain("只能写 memory/ 目录；不删除任何内容");
    // 归档是剪切式移入，不是另存副本
    expect(APPLY_PROMPT).toContain("memory/archive/");
    expect(APPLY_PROMPT).toContain("剪切式移入");
    // 索引约束——MEMORY.md 超行会劣化系统提示
    expect(APPLY_PROMPT).toContain("不超过 200 行");
    // 完成后回复 JSON 契约（applied/skipped 由 dream.ts 解析）
    expect(APPLY_PROMPT).toContain('"applied"');
    expect(APPLY_PROMPT).toContain('"skipped"');
  });

  it("planUserText / applyUserText：拼接结构与时段格式锁定", () => {
    const plan = "PROMPT-BODY";
    const from = new Date(2026, 11, 14, 8, 5).getTime(); // 本地时区 2026-12-14 08:05
    const to = new Date(2026, 11, 14, 9, 30).getTime();
    const user = planUserText(plan, "转录正文第一行", from, to);
    // 结构：提示词在前，接【转录时段】行，再接【转录正文】与原文
    expect(user.startsWith(`${plan}【转录时段】`)).toBe(true);
    expect(user).toContain("2026-12-14 08:05 ～ 2026-12-14 09:30");
    expect(user.endsWith("【转录正文】\n转录正文第一行")).toBe(true);
    // 执行阶段：提示词 + 已校验计划 JSON 原文直拼
    expect(applyUserText("EXEC", '{"corrected":[]}')).toBe('EXEC【已校验计划】\n{"corrected":[]}');
  });
});
