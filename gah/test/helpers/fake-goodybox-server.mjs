// 测试夹具：goodybox 契约全量 mock server——按 goodybox-tools.json 注册全部
// 工具名，通用处理器原样回显入参（name/args 进返回文本），未注册名报 isError。
// 用于「GAH 适配器 × 31 件工具」的全量 round-trip 测试（真 server 的工具
// 清单一致性由真集成用例断言）。
import { readFileSync } from "node:fs";
import { Server } from "@modelcontextprotocol/sdk/server/index.js";
import { StdioServerTransport } from "@modelcontextprotocol/sdk/server/stdio.js";
import {
  CallToolRequestSchema,
  ListToolsRequestSchema,
} from "@modelcontextprotocol/sdk/types.js";

const contract = JSON.parse(
  readFileSync(new URL("./goodybox-tools.json", import.meta.url), "utf8"),
);
const names = contract.tools.map((t) => t.name);

const server = new Server(
  { name: "fake-goodybox", version: "0.0.1" },
  { capabilities: { tools: {} } },
);
server.setRequestHandler(ListToolsRequestSchema, async () => ({
  tools: names.map((name) => ({
    name,
    description: `mock of ${name}`,
    inputSchema: { type: "object", properties: {} },
  })),
}));
server.setRequestHandler(CallToolRequestSchema, async (req) => {
  const name = req.params.name;
  if (!names.includes(name)) {
    return { isError: true, content: [{ type: "text", text: `unknown tool: ${name}` }] };
  }
  return {
    content: [{ type: "text", text: JSON.stringify({ tool: name, ok: true, args: req.params.arguments ?? {} }) }],
  };
});
await server.connect(new StdioServerTransport());
