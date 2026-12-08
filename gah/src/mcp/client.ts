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

/**
 * 自定义 server 环境白名单（工单批3-4）：此前自定义 server 以
 * {...process.env, ...spec.env} 整体继承父环境，DEEPSEEK_API_KEY/GLM_API_KEY
 * 等机密会泄漏给任意第三方子进程——改为只放行子进程启动所需的最小集
 *（存在才带），spec.env 覆盖合并。批2 追加七枚身份类标准路径键
 *（USERPROFILE/HOMEDRIVE/HOMEPATH/LOCALAPPDATA/APPDATA/PROGRAMFILES/
 * PROGRAMDATA）：npx/uvx 型 server 定位用户目录/包缓存必需，均非机密；
 * 凭据类变量绝不放行。
 * parentEnv 可注入（测试矩阵用）；内置九模块不走此路（自家 exe，保持 SDK
 * 缺省安全继承不变）。
 */
const CUSTOM_ENV_WHITELIST = [
  "SystemRoot",
  "SystemDrive",
  "TEMP",
  "TMP",
  "PATH",
  "PATHEXT",
  "COMSPEC",
  "USERPROFILE",
  "HOMEDRIVE",
  "HOMEPATH",
  "LOCALAPPDATA",
  "APPDATA",
  "PROGRAMFILES",
  "PROGRAMDATA",
];

export function buildCustomServerEnv(
  spec: { env?: Record<string, string> },
  parentEnv: NodeJS.ProcessEnv = process.env,
): Record<string, string> {
  const out: Record<string, string> = {};
  // Windows 环境键习惯大小写混用（SystemRoot/PATH/Tmp…），按不区分大小写匹配
  const byUpper = new Map(
    Object.entries(parentEnv).map(([k, v]) => [k.toUpperCase(), [k, v] as const]),
  );
  for (const wanted of CUSTOM_ENV_WHITELIST) {
    const hit = byUpper.get(wanted.toUpperCase());
    if (hit && typeof hit[1] === "string") out[hit[0]] = hit[1];
  }
  return { ...out, ...(spec.env ?? {}) };
}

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
  /** 死连接补拉去重（工单批3-3）：同一 server 并发失败只补拉一次，防递归风暴 */
  private readonly reviving = new Set<string>();
  /** stop 后禁补拉：关停路径里 revive 不得再拉起新子进程 */
  private stopped = false;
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
    this.stopped = false; // 对账即恢复拉起资格（stop 后再 reconcile 合法）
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
    this.stopped = true; // 此后 revive 不再补拉（防关停竞态漏出子进程）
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

  /**
   * 死连接补拉（工单批3-3，防永久失联）：工具调用因连接已死抛错时触发——
   * 每次「调用」至多补拉一次：reviving 按 key 去重防并发风暴；conns 已有活
   * 连接（onclose 先行收口后他路已重连）则跳过；stop 后不再拉起。重启失败
   * 仍落 idle.failed（startOne 口径），不抛不递归，本次调用照旧回错误文本。
   */
  private async revive(key: string): Promise<void> {
    if (this.stopped || this.reviving.has(key) || this.conns.has(key)) return;
    const spec = this.idle.get(key)?.spec;
    if (!spec || !spec.enabled) return;
    this.reviving.add(key);
    try {
      await this.startOne(spec);
    } finally {
      this.reviving.delete(key);
    }
  }

  /** 拉起单 server：失败只记 idle.failed + 错误摘要，不抛 */
  private async startOne(spec: McpServerSpec): Promise<void> {
    try {
      const transport = new StdioClientTransport({
        command: spec.command,
        args: spec.args ?? [],
        // 内置九模块（spec.env 缺省）保持 SDK 缺省安全继承不变；自定义 server
        // 走 buildCustomServerEnv 白名单——不再整体继承父环境，防机密泄漏
        env: spec.kind === "user" ? buildCustomServerEnv(spec) : spec.env,
        stderr: "ignore", // server 的诊断走 stderr，混入会污染我们的日志面
      });
      // 子进程死亡感知（工单批3-3）：stdio server 崩溃后 SDK 触发 transport
      // onclose——收口 conns + 落 idle.failed，snapshot 不再假报 connected、
      // 工具面即时清空（不必等工具调用 120s 超时才败）。必须在 client.connect
      // 之前挂：SDK 会把既有 onclose 链进 Protocol 内务（在飞请求即刻拒绝）；
      // 身份核对用 transport 本体——closeConn 先删 conns 再 client.close()，
      // 主动收口/重启后旧连接触发的 onclose 在此自然短路，不误报为死亡
      transport.onclose = () => {
        if (this.conns.get(spec.key)?.transport !== transport) return;
        this.conns.delete(spec.key);
        this.idle.set(spec.key, {
          spec,
          state: "failed",
          error: `MCP server 进程已退出（${spec.title}）`,
        });
      };
      const client = new Client({ name: this.clientName, version: "0.1.0" });
      await client.connect(transport, { timeout: LIST_TIMEOUT_MS });
      const listed = await client.listTools({}, { timeout: LIST_TIMEOUT_MS });
      const conn: McpConnection = {
        spec,
        client,
        transport,
        tools: listed.tools.map((t) => this.adapt(spec.key, client, t.name, t.description ?? "", t.inputSchema)),
      };
      this.idle.delete(spec.key);
      this.conns.set(spec.key, conn);
    } catch (err) {
      this.conns.delete(spec.key);
      this.idle.set(spec.key, { spec, state: "failed", error: String(err) });
    }
  }

  private adapt(
    key: string,
    client: Client,
    name: string,
    description: string,
    inputSchema: unknown,
  ): GahTool {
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
          // 连接已死兜底补拉（每次调用至多一次，见 revive 注释）：本次调用
          // 如实回错误文本给模型自纠，补拉成功后下一轮调用即恢复
          void this.revive(key);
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
