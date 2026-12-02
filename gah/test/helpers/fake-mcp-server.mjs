// 测试夹具：假 MCP stdio server（SDK 低层 Server 实现，零 zod 依赖）。
// echo=原样回显文本；fail=必失败（isError）——适配器两分支的对照物。
import { Server } from "@modelcontextprotocol/sdk/server/index.js";
import { StdioServerTransport } from "@modelcontextprotocol/sdk/server/stdio.js";
import {
  CallToolRequestSchema,
  ListToolsRequestSchema,
} from "@modelcontextprotocol/sdk/types.js";

const server = new Server(
  { name: "fake-mcp", version: "0.0.1" },
  { capabilities: { tools: {} } },
);
server.setRequestHandler(ListToolsRequestSchema, async () => ({
  tools: [
    {
      name: "echo",
      description: "原样回显",
      inputSchema: {
        type: "object",
        properties: { text: { type: "string" } },
        required: ["text"],
      },
    },
    {
      name: "fail",
      description: "必失败",
      inputSchema: { type: "object", properties: {} },
    },
  ],
}));
server.setRequestHandler(CallToolRequestSchema, async (req) => {
  const name = req.params.name;
  if (name === "echo") {
    return {
      content: [{ type: "text", text: "echo:" + String(req.params.arguments?.text ?? "") }],
    };
  }
  return { isError: true, content: [{ type: "text", text: "故意失败" }] };
});
await server.connect(new StdioServerTransport());
