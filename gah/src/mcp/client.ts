// ============================================================
// MCP 多 server Hub（T-120 拆分）：按模块/用户配置并行管理 N 个 stdio
// server——内置模块 server（goodybox_mcp_<模块>.exe）与用户自定义 server
// 统一拉起、适配工具、汇报状态（ZCode「Settings → MCP」口径：每条可见
// 连接状态与错误）。对齐 ZCode「插件=功能模块=一个 MCP server」的组织法。
// 工具错误（isError）以文本回给模型自纠，不抛——与 fs 工具口径一致。
// ============================================================

import { Client } from "@modelcontextprotocol/sdk/client/index.js";
import { StdioClientTransport } from "@modelcontextprotocol/sdk/client/stdio.js";
import type { Tool as GahTool } from "../loop/loop.ts";
import type { ToolSpec } from "../provider/types.ts";

const CALL_TIMEOUT_MS = 120_000; // 域工具含 OCR/截图等重活，上限放宽
const LIST_TIMEOUT_MS = 15_000;

export type McpServerKind = "builtin" | "user";
export type McpServerState = "connected" | "failed" | "disabled";

/** 一个 MCP server 的期望形态（reconcile 的输入；内置与用户自定义同构） */
export interface McpServerSpec {
  /** 唯一键：内置 = 模块 id；用户自定义 = 配置键名 */
  key: string;
  kind: McpServerKind;
  /** 展示名（内置 = 中文模块名；用户自定义 = 配置键名） */
  title: string;
  command: string;
  args?: string[];
  /** 额外环境变量（机密经此注入，不落日志） */
  env?: Record<string, string>;
  /** 关 = 不拉起、工具不进工具面 */
  enabled: boolean;
}

/** 单 server 状态快照（GET /mcp 载荷；ZCode Settings → MCP 同口径） */
export interface McpServerSnapshot {
  key: string;
  kind: McpServerKind;
  title: string;
  command: string;
  enabled: boolean;
  status: McpServerState;
  /** failed 时的错误摘要 */
  error?: string;
  tools: Array<{ name: string; description: string }>;
}

interface McpConnection {
  spec: McpServerSpec;
  client: Client;
  transport: StdioClientTransport;
  tools: GahTool[];
}

export class McpHub {
  private readonly conns = new Map<string, McpConnection>();
  /** 非连接态记录（disabled / failed），快照与重试 reconcile 用 */
  private readonly idle = new Map<string, { spec: McpServerSpec; state: McpServerState; error?: string }>();
  private readonly clientName: string;

  constructor(opts: { clientName?: string } = {}) {
    this.clientName = opts.clientName ?? "gah";
  }

  /**
   * 对账（热生效的唯一入口）：期望形态进来，Hub 差分拉起/停收——
   * 新启用的 server 立即 spawn+握手；被删/停用的连接立即收口；
   * command/args/env 变化即重启；failed 的 server 每次对账都重试。
   * 永不抛（单 server 失败只记状态，不拖累其余 server 与调用方）。
   */
  async reconcile(specs: McpServerSpec[]): Promise<void> {
    const wanted = new Map(specs.map((s) => [s.key, s]));
    // 停收：不再期望的、或期望但被停用的
    for (const [key, conn] of [...this.conns]) {
      const next = wanted.get(key);
      if (!next || !next.enabled || this.specChanged(conn.spec, next)) {
        await this.closeConn(key);
      }
    }
    for (const [key, entry] of [...this.idle]) {
      if (!wanted.has(key)) this.idle.delete(key);
    }
    // 拉起：期望且启用、但尚未连接（或形态变了）的
    for (const spec of wanted.values()) {
      if (!spec.enabled) {
        this.idle.set(spec.key, { spec, state: "disabled" });
        continue;
      }
      if (this.conns.has(spec.key)) continue;
      await this.startOne(spec);
    }
  }

  /** 当前进模型工具面的全部工具（只含 connected server） */
  allTools(): GahTool[] {
    return [...this.conns.values()].flatMap((c) => c.tools);
  }

  /** 快照（GET /mcp）：连接/停用/失败三态 + 各自工具清单 */
  snapshot(): McpServerSnapshot[] {
    const out: McpServerSnapshot[] = [];
    for (const spec of this.orderedSpecs()) {
      const conn = this.conns.get(spec.key);
      if (conn) {
        out.push({
          key: spec.key,
          kind: spec.kind,
          title: spec.title,
          command: spec.command,
          enabled: true,
          status: "connected",
          tools: conn.tools.map((t) => ({
            name: t.spec.name,
            description: t.spec.description,
          })),
        });
        continue;
      }
      const idle = this.idle.get(spec.key);
      out.push({
        key: spec.key,
        kind: spec.kind,
        title: spec.title,
        command: spec.command,
        enabled: spec.enabled,
        status: idle?.state ?? "disabled",
        error: idle?.error,
        tools: [],
      });
    }
    return out;
  }

  async stop(): Promise<void> {
    for (const key of [...this.conns.keys()]) await this.closeConn(key);
    this.idle.clear();
  }

  private orderedSpecs(): McpServerSpec[] {
    const specs = [
      ...[...this.conns.values()].map((c) => c.spec),
      ...[...this.idle.values()].map((e) => e.spec),
    ];
    const seen = new Set<string>();
    const out: McpServerSpec[] = [];
    for (const s of specs) {
      if (seen.has(s.key)) continue;
      seen.add(s.key);
      out.push(s);
    }
    return out;
  }

  private specChanged(a: McpServerSpec, b: McpServerSpec): boolean {
    return (
      a.command !== b.command ||
      JSON.stringify(a.args ?? []) !== JSON.stringify(b.args ?? []) ||
      JSON.stringify(a.env ?? {}) !== JSON.stringify(b.env ?? {})
    );
  }

  private async closeConn(key: string): Promise<void> {
    const conn = this.conns.get(key);
    if (!conn) return;
    this.conns.delete(key);
    await conn.client.close().catch(() => {});
  }

  /** 拉起单 server：失败只记 idle.failed + 错误摘要，不抛 */
  private async startOne(spec: McpServerSpec): Promise<void> {
    try {
      const transport = new StdioClientTransport({
        command: spec.command,
        args: spec.args ?? [],
        // 自定义 env 存在时 SDK 会整体替换默认继承环境——显式并上
        // process.env 保 PATH/SystemRoot 等在 Windows 可用
        env: spec.env ? { ...process.env, ...spec.env } as Record<string, string> : undefined,
        stderr: "ignore", // server 的诊断走 stderr，混入会污染我们的日志面
      });
      const client = new Client({ name: this.clientName, version: "0.1.0" });
      await client.connect(transport, { timeout: LIST_TIMEOUT_MS });
      const listed = await client.listTools({}, { timeout: LIST_TIMEOUT_MS });
      const tools = listed.tools.map((t) => this.adapt(client, t.name, t.description ?? "", t.inputSchema));
      this.idle.delete(spec.key);
      this.conns.set(spec.key, { spec, client, transport, tools });
    } catch (err) {
      this.conns.delete(spec.key);
      this.idle.set(spec.key, { spec, state: "failed", error: String(err) });
    }
  }

  private adapt(client: Client, name: string, description: string, inputSchema: unknown): GahTool {
    const spec: ToolSpec = {
      name,
      description,
      parameters:
        inputSchema && typeof inputSchema === "object"
          ? (inputSchema as ToolSpec["parameters"])
          : { type: "object", properties: {} },
    };
    return {
      spec,
      execute: async (argsText: string) => {
        let args: Record<string, unknown>;
        try {
          args = JSON.parse(argsText) as Record<string, unknown>;
        } catch {
          return "错误：入参不是合法 JSON";
        }
        let result: {
          isError?: boolean;
          content?: Array<{ type: string; text?: string }>;
        };
        try {
          result = (await client.callTool(
            { name, arguments: args },
            undefined,
            { timeout: CALL_TIMEOUT_MS },
          )) as typeof result;
        } catch (err) {
          return `错误：${String(err)}`;
        }
        const text = (result.content ?? [])
          .map((c) => (c.type === "text" ? (c.text ?? "") : ""))
          .filter((s) => s.length > 0)
          .join("\n");
        if (result.isError) return `错误：${text || "工具报告失败"}`;
        return text;
      },
    };
  }
}
