// ============================================================
// MCP stdio 客户端（官方 SDK）：拉起 goodybox_mcp_server，把域工具适配成
// GAH Tool。蓝图 §3 src/mcp「官方 SDK → goodybox_mcp_server + 未来扩展」；
// 越界能力唯一通道（第一方、白名单、天然审计——需求 D4/D6 口径）。
// 工具错误（isError）以文本回给模型自纠，不抛——与 fs 工具口径一致。
// ============================================================

import { Client } from "@modelcontextprotocol/sdk/client/index.js";
import { StdioClientTransport } from "@modelcontextprotocol/sdk/client/stdio.js";
import type { Tool as GahTool } from "../loop/loop.ts";
import type { ToolSpec } from "../provider/types.ts";

const CALL_TIMEOUT_MS = 120_000; // 域工具含 OCR/截图等重活，上限放宽
const LIST_TIMEOUT_MS = 15_000;

export interface McpManagerOptions {
  /** server 可执行文件绝对路径（goodybox_mcp_server.exe） */
  command: string;
  args?: string[];
  clientName?: string;
}

export class McpManager {
  private client: Client | null = null;
  private transport: StdioClientTransport | null = null;
  private readonly opts: Required<Pick<McpManagerOptions, "args" | "clientName">> & McpManagerOptions;

  constructor(opts: McpManagerOptions) {
    this.opts = { args: [], clientName: "gah", ...opts };
  }

  /** 拉起 server + initialize + tools/list → 适配成 GAH Tool 数组 */
  async start(): Promise<GahTool[]> {
    this.transport = new StdioClientTransport({
      command: this.opts.command,
      args: this.opts.args,
      stderr: "ignore", // server 的诊断走 stderr，混入会污染我们的日志面
    });
    this.client = new Client({ name: this.opts.clientName, version: "0.1.0" });
    await this.client.connect(this.transport, { timeout: LIST_TIMEOUT_MS });

    const listed = await this.client.listTools({}, { timeout: LIST_TIMEOUT_MS });
    return listed.tools.map((t) => this.adapt(t.name, t.description ?? "", t.inputSchema));
  }

  async close(): Promise<void> {
    if (this.client) {
      await this.client.close().catch(() => {});
      this.client = null;
      this.transport = null;
    }
  }

  private adapt(name: string, description: string, inputSchema: unknown): GahTool {
    const spec: ToolSpec = {
      name,
      description,
      parameters:
        inputSchema && typeof inputSchema === "object"
          ? (inputSchema as ToolSpec["parameters"])
          : { type: "object", properties: {} },
    };
    const client = () => {
      if (!this.client) throw new Error("MCP 客户端已关闭");
      return this.client;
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
          result = (await client().callTool(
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
