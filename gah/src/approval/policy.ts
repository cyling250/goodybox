// ============================================================
// 审批 seam（蓝图 §3 src/approval）：M1 = 规则引擎——内置围栏工具与第一方
// 白名单（goodybox_* 域工具=越界唯一通道，D4/D6 口径）放行，其余走
// fallback；缺省拒绝。GoodyBox 卡片应答面随 M2 交互闭环经 fallback 接入
// （「GoodyBox 当审批应答权威」是 R-14 后的独立决策项）。审计轨迹=feed
// 的 tool-call/tool-result 事件流。
// ============================================================

export interface ApprovalRequest {
  tool: string;
  /** 给审批者的单行说明（M2 卡片用） */
  summary: string;
}

export type ApprovalDecision = "allow" | "deny";

export interface ApprovalPolicy {
  /** 显式放行的工具名（默认内置：fs/grep/shell——围栏在工具层自证） */
  allowTools?: string[];
  /** 前缀白名单（第一方域工具 goodybox_*） */
  allowPrefixes?: string[];
  /** 其余工具的裁决面（卡片应答 M2 接入）；缺省=拒绝 */
  fallback?: (req: ApprovalRequest) => Promise<ApprovalDecision>;
}

export interface ApprovalVerdict {
  decision: ApprovalDecision;
  reason: string;
}

const DEFAULT_ALLOW_TOOLS = ["fs", "grep", "shell", "ask_user", "schedule_wake"];
const DEFAULT_ALLOW_PREFIXES = ["goodybox_"];

export class ApprovalGate {
  private readonly allowTools: Set<string>;
  private readonly allowPrefixes: string[];
  private readonly fallback?: (req: ApprovalRequest) => Promise<ApprovalDecision>;

  constructor(policy: ApprovalPolicy = {}) {
    this.allowTools = new Set(policy.allowTools ?? DEFAULT_ALLOW_TOOLS);
    this.allowPrefixes = policy.allowPrefixes ?? DEFAULT_ALLOW_PREFIXES;
    this.fallback = policy.fallback;
  }

  async check(tool: string, summary = tool): Promise<ApprovalVerdict> {
    if (this.allowTools.has(tool)) {
      return { decision: "allow", reason: "内置围栏工具" };
    }
    if (this.allowPrefixes.some((p) => tool.startsWith(p))) {
      return { decision: "allow", reason: "第一方白名单" };
    }
    if (this.fallback) {
      const decision = await this.fallback({ tool, summary });
      return {
        decision,
        reason: decision === "allow" ? "审批应答放行" : "审批应答拒绝",
      };
    }
    return { decision: "deny", reason: "不在白名单且无审批应答面（默认拒绝）" };
  }
}

/** 工具包装：execute 前过闸；拒绝以文本返回（模型可见原因），不抛 */
export function withApproval<T extends { spec: { name: string }; execute(a: string): Promise<string> }>(
  tool: T,
  gate: ApprovalGate,
): T {
  const execute = tool.execute.bind(tool);
  return {
    ...tool,
    execute: async (argsText: string) => {
      const verdict = await gate.check(tool.spec.name);
      if (verdict.decision === "deny") {
        return `错误：审批拒绝——${verdict.reason}`;
      }
      return execute(argsText);
    },
  };
}
