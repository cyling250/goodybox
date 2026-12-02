// 审批 seam 用例：白名单/前缀/fallback/默认拒绝/包装器拒绝文本
import { describe, expect, it } from "vitest";
import { ApprovalGate, withApproval } from "../src/approval/policy.ts";
import type { Tool } from "../src/loop/loop.ts";

function stubTool(name: string): Tool {
  return {
    spec: { name, description: "", parameters: { type: "object", properties: {} } },
    execute: async () => "ok",
  };
}

describe("ApprovalGate", () => {
  it("内置围栏工具与 goodybox_ 前缀放行", async () => {
    const gate = new ApprovalGate();
    expect((await gate.check("fs")).decision).toBe("allow");
    expect((await gate.check("grep")).decision).toBe("allow");
    expect((await gate.check("shell")).decision).toBe("allow");
    expect((await gate.check("goodybox_todo_list")).decision).toBe("allow");
    expect((await gate.check("goodybox_")).decision).toBe("allow");
  });

  it("未知工具默认拒绝（无审批应答面）", async () => {
    const gate = new ApprovalGate();
    const v = await gate.check("rm_rf_everything");
    expect(v.decision).toBe("deny");
    expect(v.reason).toContain("默认拒绝");
  });

  it("fallback 裁决生效（卡片应答面 M2 接入口）", async () => {
    const gate = new ApprovalGate({
      allowTools: [],
      allowPrefixes: [],
      fallback: async () => "allow",
    });
    expect((await gate.check("anything")).decision).toBe("allow");
    const denying = new ApprovalGate({
      allowTools: [],
      allowPrefixes: [],
      fallback: async () => "deny",
    });
    expect((await denying.check("anything")).decision).toBe("deny");
  });

  it("withApproval 包装：拒绝以文本返回不抛，放行直通", async () => {
    const denying = new ApprovalGate({ allowTools: [], allowPrefixes: [] });
    const wrapped = withApproval(stubTool("custom_tool"), denying);
    const out = await wrapped.execute("{}");
    expect(out).toContain("审批拒绝");
    const allowing = new ApprovalGate({ allowTools: ["custom_tool"], allowPrefixes: [] });
    const pass = withApproval(stubTool("custom_tool"), allowing);
    expect(await pass.execute("{}")).toBe("ok");
  });
});
