// CRON 双端一致性镜像清单（R5-T06，运行 #5 批 D）：同一组表达式字面量在
// TS（本文件）与 C++（tests/domain_tests.cpp agentHarnessCronMirror）两侧
// 各断言一轮同判定——镜像清单见对侧，改动必须双侧同步（合法 9 + 非法 13）。
import { describe, expect, it } from "vitest";
import { cronValid } from "../src/schedule/cron.ts";

// 与 C++ 侧 agentHarnessCronMirror 逐字对齐（改动须双侧同步）
const VALID = [
  "* * * * *", // 全星：每分钟
  "*/5 * * * *", // 步进
  "0 9 * * 1-5", // 工作日区间
  "0 4 1,15 * *", // 列表
  "59 23 31 12 7", // 五段边界极值 + 周日 7（归一 0）
  "0 0 * * 0", // 周日 0 形态（0/7 双写口径的另一侧）
  "1-10,20 */2 * * *", // 区间列表 + 步进混合
  "1-30/5 * * * *", // 区间步进（a-b/n）
  "  0 9 * * *  ", // 前后空白容错（两侧都按 \s+ 切段）
];
const INVALID = [
  "60 * * * *", // 分越界（0-59）
  "* 24 * * *", // 时越界（0-23）
  "* * 0 * *", // 日越界（1-31）
  "* * * 13 *", // 月越界（1-12）
  "* * * * 8", // 周越界（0-7）
  "* * * * 8-10", // 周越界区间
  "* * * *", // 缺段（四段）
  "* * * * * *", // 多段（六段）
  "@daily", // 简写不支持（零依赖五段解析器）
  "@hourly", // 简写不支持（同上）
  "", // 空串
  "a * * * *", // 非数字
  "*/0 * * * *", // 步进非正
];

describe("cronValid 镜像清单（与 C++ domain_tests 互为镜像）", () => {
  it("合法 9 条全过", () => {
    for (const e of VALID) expect(cronValid(e), `应合法：${JSON.stringify(e)}`).toBe(true);
  });

  it("非法 13 条全拒", () => {
    for (const e of INVALID) expect(cronValid(e), `应非法：${JSON.stringify(e)}`).toBe(false);
  });
});
