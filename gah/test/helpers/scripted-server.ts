// 测试夹具：脚本化 OpenAI 兼容端点。按序回放响应（SSE 帧序列或错误状态），
// 记录收到的请求体与鉴权头——provider 重试/累积逻辑的对照物。
import http from "node:http";
import type { AddressInfo } from "node:net";

export type ScriptEntry =
  | { status: number; body: string }
  | { sse: string[] };

export interface ScriptedServer {
  baseURL: string;
  seen: Array<{ body: string; auth: string | undefined }>;
  close(): Promise<void>;
}

export function sseFrame(obj: unknown): string {
  return `data: ${JSON.stringify(obj)}\n\n`;
}

export async function startScriptedServer(script: ScriptEntry[]): Promise<ScriptedServer> {
  const seen: Array<{ body: string; auth: string | undefined }> = [];
  const server = http.createServer((req, res) => {
    const chunks: Buffer[] = [];
    req.on("data", (c: Buffer) => chunks.push(c));
    req.on("end", () => {
      seen.push({
        body: Buffer.concat(chunks).toString("utf8"),
        auth: req.headers.authorization,
      });
      const entry = script.shift();
      if (!entry) {
        res.writeHead(500, { "content-type": "application/json" });
        res.end(JSON.stringify({ error: "script exhausted" }));
        return;
      }
      if ("status" in entry) {
        res.writeHead(entry.status, { "content-type": "application/json" });
        res.end(entry.body);
        return;
      }
      res.writeHead(200, { "content-type": "text/event-stream" });
      for (const frame of entry.sse) res.write(frame);
      res.end();
    });
  });
  await new Promise<void>((resolve) => server.listen(0, "127.0.0.1", resolve));
  const addr = server.address() as AddressInfo;
  return {
    baseURL: `http://127.0.0.1:${addr.port}/v1`,
    seen,
    close: () => new Promise<void>((resolve) => server.close(() => resolve())),
  };
}
