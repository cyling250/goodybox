// ============================================================
// HTTP 控制面（蓝图 §3 src/gateway）：M0 先落 wake/feed/events/health
// 四端点；chat/task/answer 七组端点随 M2 交互闭环补齐。仅绑 127.0.0.1，
// 单 token 鉴权（/health 豁免——看门狗探活与孤儿探测不需要 token）。
// ============================================================

import http from "node:http";
import { randomBytes } from "node:crypto";
import type { AddressInfo } from "node:net";
import type { Feed } from "../feed/feed.ts";
import type { WakeInbox } from "../session/inbox.ts";

export interface Gateway {
  url: string; // http://127.0.0.1:<port>/?token=<token>（stdout 捕获行用）
  port: number;
  token: string;
  close(): Promise<void>;
}

const SSE_REPLAY = 50;
const SSE_HEARTBEAT_MS = 15_000;
const MAX_WAKE_TEXT_BYTES = 64 * 1024;

function json(res: http.ServerResponse, status: number, body: unknown): void {
  res.writeHead(status, { "content-type": "application/json; charset=utf-8" });
  res.end(JSON.stringify(body));
}

async function readBody(req: http.IncomingMessage, capBytes: number): Promise<string> {
  return new Promise((resolve, reject) => {
    const chunks: Buffer[] = [];
    let size = 0;
    req.on("data", (c: Buffer) => {
      size += c.length;
      if (size > capBytes) {
        reject(new Error("body too large"));
        req.destroy();
        return;
      }
      chunks.push(c);
    });
    req.on("end", () => resolve(Buffer.concat(chunks).toString("utf8")));
    req.on("error", reject);
  });
}

export async function startGateway(opts: {
  port?: number;
  feed: Feed;
  inbox: WakeInbox;
}): Promise<Gateway> {
  const token = randomBytes(24).toString("hex");
  const { feed, inbox } = opts;

  const server = http.createServer((req, res) => {
    const url = new URL(req.url ?? "/", "http://127.0.0.1");
    const route = `${req.method} ${url.pathname}`;

    // 探活豁免鉴权（无信息量）
    if (route === "GET /health") {
      json(res, 200, { ok: true });
      return;
    }

    // 单 token：Authorization: Bearer 或 ?token=（stdout 捕获 URL 直开用）
    const given =
      (req.headers.authorization ?? "").replace(/^Bearer\s+/i, "").trim() ||
      url.searchParams.get("token") ||
      "";
    if (given !== token) {
      json(res, 401, { error: "unauthorized" });
      return;
    }

    if (route === "POST /wake") {
      void (async () => {
        try {
          const body = await readBody(req, MAX_WAKE_TEXT_BYTES + 4096);
          const parsed = JSON.parse(body) as { source?: string; text?: string };
          const text = typeof parsed.text === "string" ? parsed.text : "";
          if (!text.trim()) {
            json(res, 400, { error: "text required" });
            return;
          }
          if (Buffer.byteLength(text, "utf8") > MAX_WAKE_TEXT_BYTES) {
            json(res, 413, { error: "text too large" });
            return;
          }
          const item = await inbox.enqueue(parsed.source ?? "gateway", text);
          json(res, 200, { accepted: true, id: item.id });
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }

    if (route === "GET /feed") {
      const limit = Math.min(Number(url.searchParams.get("limit")) || 50, 200);
      json(res, 200, { events: feed.recent(limit) });
      return;
    }

    if (route === "GET /events") {
      res.writeHead(200, {
        "content-type": "text/event-stream",
        "cache-control": "no-cache",
        connection: "keep-alive",
      });
      res.write("retry: 3000\n\n");
      for (const evt of feed.recent(SSE_REPLAY)) {
        res.write(`data: ${JSON.stringify(evt)}\n\n`);
      }
      const unsubscribe = feed.subscribe((e) => {
        res.write(`data: ${JSON.stringify(e)}\n\n`);
      });
      const heartbeat = setInterval(() => res.write(": ping\n\n"), SSE_HEARTBEAT_MS);
      req.on("close", () => {
        clearInterval(heartbeat);
        unsubscribe();
      });
      return;
    }

    json(res, 404, { error: "not found" });
  });

  await new Promise<void>((resolve, reject) => {
    server.once("error", reject);
    server.listen(opts.port ?? 0, "127.0.0.1", () => resolve());
  });
  const addr = server.address() as AddressInfo;

  return {
    url: `http://127.0.0.1:${addr.port}/?token=${token}`,
    port: addr.port,
    token,
    close: () =>
      new Promise<void>((resolve) => {
        server.close(() => resolve());
      }),
  };
}
