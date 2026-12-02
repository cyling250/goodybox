// gateway 用例：单 token 鉴权、wake 入箱、feed 回放、SSE 推流
import { mkdtemp } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { Feed } from "../src/feed/feed.ts";
import { startGateway, type Gateway } from "../src/gateway/server.ts";
import { WakeInbox } from "../src/session/inbox.ts";

const gateways: Gateway[] = [];

afterEach(async () => {
  while (gateways.length > 0) await gateways.pop()!.close();
});

/** 测试用收件箱：文件落临时目录（wake 会真实写盘，不在包根留残留） */
async function testInbox(): Promise<WakeInbox> {
  const dir = await mkdtemp(path.join(tmpdir(), "gah-gw-"));
  return new WakeInbox(path.join(dir, "wake.jsonl"));
}

async function start(feed: Feed, inbox: WakeInbox): Promise<Gateway> {
  const gw = await startGateway({ port: 0, feed, inbox });
  gateways.push(gw);
  return gw;
}

function post(gw: Gateway, path: string, body: unknown, token?: string) {
  return fetch(`http://127.0.0.1:${gw.port}${path}`, {
    method: "POST",
    headers: {
      "content-type": "application/json",
      ...(token ? { authorization: `Bearer ${token}` } : {}),
    },
    body: JSON.stringify(body),
  });
}

describe("gateway", () => {
  it("/health 豁免鉴权；其余无 token 401", async () => {
    const gw = await start(new Feed(), await testInbox());
    const health = await fetch(`http://127.0.0.1:${gw.port}/health`);
    expect(health.status).toBe(200);
    const noAuth = await fetch(`http://127.0.0.1:${gw.port}/feed`);
    expect(noAuth.status).toBe(401);
    const badToken = await post(gw, "/wake", { text: "x" }, "wrong");
    expect(badToken.status).toBe(401);
  });

  it("POST /wake 入收件箱并回 id；空 text 400", async () => {
    const inbox = await testInbox();
    const gw = await start(new Feed(), inbox);
    const ok = await post(gw, "/wake", { source: "manual", text: "看看日历" }, gw.token);
    expect(ok.status).toBe(200);
    const body = (await ok.json()) as { accepted: boolean; id: string };
    expect(body.accepted).toBe(true);
    expect(inbox.takeNextPending()?.text).toBe("看看日历");
    expect(inbox.takeNextPending()?.source).toBe("manual");

    const empty = await post(gw, "/wake", { text: "   " }, gw.token);
    expect(empty.status).toBe(400);
  });

  it("GET /feed 回放已发布事件（token 经 query 也认）", async () => {
    const feed = new Feed();
    feed.publish("run-started", "run-1", { note: "一" });
    feed.publish("run-finished", "run-1", { reply: "办完了" });
    const gw = await start(feed, await testInbox());
    const resp = await fetch(`http://127.0.0.1:${gw.port}/feed?limit=10&token=${gw.token}`);
    const body = (await resp.json()) as { events: Array<{ type: string }> };
    expect(body.events.map((e) => e.type)).toEqual(["run-started", "run-finished"]);
  });

  it("SSE /events：先回放近期事件，再实时推送新事件", async () => {
    const feed = new Feed();
    feed.publish("run-started", "run-1");
    const gw = await start(feed, await testInbox());
    const resp = await fetch(`http://127.0.0.1:${gw.port}/events?token=${gw.token}`);
    expect(resp.headers.get("content-type")).toContain("text/event-stream");

    const reader = resp.body!.getReader();
    const decoder = new TextDecoder();
    let buffer = "";
    const readFrame = async (): Promise<string> => {
      for (;;) {
        const nl = buffer.indexOf("\n\n");
        if (nl >= 0) {
          const frame = buffer.slice(0, nl);
          buffer = buffer.slice(nl + 2);
          return frame;
        }
        const { done, value } = await reader.read();
        if (done) throw new Error("stream ended");
        buffer += decoder.decode(value, { stream: true });
      }
    };
    await readFrame(); // retry 行
    const replay = JSON.parse((await readFrame()).replace(/^data: /, "")) as { type: string };
    expect(replay.type).toBe("run-started");

    feed.publish("run-finished", "run-1"); // 连接后实时推送
    const live = JSON.parse((await readFrame()).replace(/^data: /, "")) as { type: string };
    expect(live.type).toBe("run-finished");
    await reader.cancel();
  });
});
