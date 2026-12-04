// ============================================================
// HTTP 控制面（蓝图 §3 src/gateway）：M2 起七组端点逐步落位——
//   M0: wake/feed/events/health
//   M2: chat（SSE 流式）/task（create·list·confirm）/question（list·answer）
// 仅绑 127.0.0.1，单 token 鉴权（/health 豁免——看门狗探活与孤儿探测
// 不需要 token）。
// ============================================================

import http from "node:http";
import { randomBytes } from "node:crypto";
import { readFileSync } from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import type { AddressInfo } from "node:net";
import type { Feed } from "../feed/feed.ts";
import type { ObsLog, ObsSnapshot } from "../obs/obs.ts";
import type { WakeInbox, WakeItem } from "../session/inbox.ts";
import type { QuestionStore } from "../questions/questions.ts";
import { taskWakeText, type TaskStore } from "../tasks/tasks.ts";
import { cronValid } from "../schedule/cron.ts";

/** /inbox 文本字段截断（三件套 prompt 千字级、手动指令可 64KB——列表够看即可） */
const INBOX_TEXT_CAP = 4000;

const EMPTY_SNAPSHOT: ObsSnapshot = { tools: [], schedules: [], calls: [], events: [] };

const WEB_DIR = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../../web");

export interface GatewayHandlers {
  /** chat.send：同步流式轮（episode 归档由实现方落账）；串行由实现方保证 */
  chat(text: string, onDelta: (t: string) => void): Promise<{ reply: string; runId: string }>;
  /** 唤醒入箱（task 创建 / question 回注的桥；dedupKey 幂等键可空） */
  enqueueWake(source: string, text: string, dedupKey?: string): Promise<{ id: string }>;
  /** 状态看板（GET /status，用户知情权：接下来要干什么/干的怎么样） */
  status(): Record<string, unknown>;
  /** 上下文管理（T-115：统计+会话消息+记忆/spill 文件清单） */
  contextList(): Record<string, unknown>;
  /** 上下文删除（message=按消息序号 / memory|spill=按文件名） */
  contextDelete(kind: string, key: string): { deleted: boolean };
  /** 上下文注入（追加 user 消息到工作会话，不触发 run） */
  contextInject(text: string): { injected: boolean };
  /** 技能清单（T-115：含逐项启用状态与技能根目录） */
  skillsList(): Record<string, unknown>;
  /** 技能刷新（重扫 skills/ 目录） */
  skillsRefresh(): Promise<Record<string, unknown>>;
  /** 技能 SKILL.md 全文（T-115 查看技能） */
  skillContent(name: string): { content: string };
  /** 技能逐项开关（关=不注入提示词装配） */
  toggleSkill(name: string, enabled: boolean): { ok: boolean };
  /** MCP 清单（T-120 重做：modules=内置模块卡片 / servers=用户自定义） */
  mcpList(): Record<string, unknown>;
  /** MCP 工具逐项开关（关=不进模型工具面） */
  toggleTool(name: string, enabled: boolean): { ok: boolean };
  /** 内置模块启停（T-120：热生效 + 持久化 config.mcp.builtin） */
  mcpModuleSet(id: string, enabled: boolean): Promise<{ ok: boolean }>;
  /** 用户自定义 server 增改（T-120：name 为键，热生效） */
  mcpServerUpsert(
    name: string,
    data: Record<string, unknown>,
  ): Promise<{ ok: boolean; error?: string }>;
  /** 用户自定义 server 删除（T-120：热收口连接） */
  mcpServerDelete(name: string): Promise<{ ok: boolean }>;
  /** 模型 API（T-120 智能体设置页唯一编辑口：读/热更新+持久化/测试连接） */
  providerGet(): Record<string, unknown>;
  providerSet(patch: Record<string, unknown>): { ok: boolean; error?: string };
  providerTest(patch: Record<string, unknown>): Promise<{ ok: boolean; reply?: string; error?: string }>;
  /** 模型思考强度（T-116：读/热切换+持久化 config.json；T-120 起为 provider 快捷口） */
  modelConfigGet(): Record<string, unknown>;
  modelConfigSet(thinking: string): { ok: boolean };
  /** 打开文件夹（skills=技能根目录 / home=GAH 家目录 / mcp-user=自定义 server 所在目录） */
  openDir(kind: string, name?: string): { ok: boolean };
  /** 个性化提示词（双层：persona 固定层只读 + AGENTS.md 个性化层可写，32KB 上限同装配口径） */
  promptGet(): Record<string, unknown>;
  promptSave(text: string): { saved: boolean; bytes: number };
  /** per-run 事件序列（收件条目工作流视图；空数组=已过保留期） */
  runEvents(runId: string): Array<{ tsMs: number; type: string; data?: unknown }>;
  /** tombstone 删除（谁都不许改，只许删；支持批量）；返回实际删除数 */
  deleteWakes(ids: string[]): Promise<number>;
  /** 结构化过滤查 runs（本地数据库） */
  queryRuns(filter: {
    source?: string; status?: string; fromMs?: number; toMs?: number;
    q?: string; limit?: number;
  }): unknown[];
  /** 类 SQL 高级查询（SELECT-only 白名单） */
  select(sql: string): { columns: string[]; rows: Record<string, unknown>[] };
  /** 自动化任务页（内置间隔 + 用户自定义清单） */
  scheduleGet(): { builtin: Record<string, string>; custom: unknown[] };
  builtinSet(patch: Record<string, string>): { written: boolean; builtin: Record<string, string> };
  customAdd(name: string, cron: string, prompt: string): { id: string };
  customUpdate(id: string, patch: Record<string, unknown>): void;
  customDelete(id: string): void;
}

export interface Gateway {
  url: string; // http://127.0.0.1:<port>/?token=<token>（stdout 捕获行用）
  port: number;
  token: string;
  close(): Promise<void>;
}

const SSE_REPLAY = 50;
const SSE_HEARTBEAT_MS = 15_000;
const MAX_TEXT_BYTES = 64 * 1024;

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
  tasks: TaskStore;
  questions: QuestionStore;
  /** 可观测性快照源（工具统计/调度统计/持久化事件回放）；缺省回空快照 */
  obs?: ObsLog;
  handlers: GatewayHandlers;
}): Promise<Gateway> {
  const token = randomBytes(24).toString("hex");
  const { feed, inbox, tasks, questions, handlers } = opts;
  const obs = opts.obs;

  const server = http.createServer((req, res) => {
    const url = new URL(req.url ?? "/", "http://127.0.0.1");
    const route = `${req.method} ${url.pathname}`;

    // 三视图单页（M2 视图宿主）：页面本身零数据，API 各自带 token 鉴权
    if (route === "GET /") {
      try {
        const html = readFileSync(path.join(WEB_DIR, "index.html"));
        res.writeHead(200, { "content-type": "text/html; charset=utf-8" });
        res.end(html);
      } catch {
        json(res, 404, { error: "web ui not found" });
      }
      return;
    }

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

    // 状态看板（用户知情权：队列/排定/任务/记忆）
    if (route === "GET /status") {
      json(res, 200, handlers.status());
      return;
    }

    // ---- 七栏目管理面（T-115）：上下文管理/技能/MCP/个性化提示词 ----
    if (route === "GET /context") {
      json(res, 200, handlers.contextList());
      return;
    }
    if (route === "POST /context/delete") {
      void (async () => {
        try {
          const body = await readBody(req, 4096);
          const { kind, key } = JSON.parse(body) as { kind?: string; key?: string };
          if (!kind || typeof key !== "string") {
            json(res, 400, { error: "kind/key required" });
            return;
          }
          json(res, 200, handlers.contextDelete(kind, key));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "POST /context/inject") {
      void (async () => {
        try {
          const body = await readBody(req, MAX_TEXT_BYTES + 4096);
          const { text } = JSON.parse(body) as { text?: string };
          if (typeof text !== "string") {
            json(res, 400, { error: "text required" });
            return;
          }
          json(res, 200, handlers.contextInject(text));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "GET /skills") {
      void (async () => {
        json(res, 200, await handlers.skillsList());
      })();
      return;
    }
    if (route === "POST /skills/refresh") {
      void (async () => {
        json(res, 200, await handlers.skillsRefresh());
      })();
      return;
    }
    if (route === "GET /skill-content") {
      const name = url.searchParams.get("name") ?? "";
      if (!name) {
        json(res, 400, { error: "name required" });
        return;
      }
      json(res, 200, handlers.skillContent(name));
      return;
    }
    if (route === "POST /skills/toggle") {
      void (async () => {
        try {
          const body = await readBody(req, 4096);
          const { name, enabled } = JSON.parse(body) as { name?: string; enabled?: boolean };
          if (!name || typeof enabled !== "boolean") {
            json(res, 400, { error: "name/enabled required" });
            return;
          }
          json(res, 200, handlers.toggleSkill(name, enabled));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "GET /mcp") {
      json(res, 200, handlers.mcpList());
      return;
    }
    if (route === "POST /mcp/toggle") {
      void (async () => {
        try {
          const body = await readBody(req, 4096);
          const { name, enabled } = JSON.parse(body) as { name?: string; enabled?: boolean };
          if (!name || typeof enabled !== "boolean") {
            json(res, 400, { error: "name/enabled required" });
            return;
          }
          json(res, 200, handlers.toggleTool(name, enabled));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    // ---- MCP 管理面（T-120）：内置模块启停 + 用户自定义 server CRUD ----
    if (route === "POST /mcp/module") {
      void (async () => {
        try {
          const body = await readBody(req, 4096);
          const { id, enabled } = JSON.parse(body) as { id?: string; enabled?: boolean };
          if (!id || typeof enabled !== "boolean") {
            json(res, 400, { error: "id/enabled required" });
            return;
          }
          json(res, 200, await handlers.mcpModuleSet(id, enabled));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "POST /mcp/servers") {
      void (async () => {
        try {
          const body = await readBody(req, 16 * 1024);
          const p = JSON.parse(body) as { name?: string } & Record<string, unknown>;
          if (!p.name || typeof p.name !== "string") {
            json(res, 400, { error: "name required" });
            return;
          }
          json(res, 200, await handlers.mcpServerUpsert(p.name, p));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "POST /mcp/servers/delete") {
      void (async () => {
        try {
          const body = await readBody(req, 4096);
          const { name } = JSON.parse(body) as { name?: string };
          if (!name || typeof name !== "string") {
            json(res, 400, { error: "name required" });
            return;
          }
          json(res, 200, await handlers.mcpServerDelete(name));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    // ---- 模型 API（T-120 智能体设置页唯一编辑口）----
    if (route === "GET /provider") {
      json(res, 200, handlers.providerGet());
      return;
    }
    if (route === "POST /provider") {
      void (async () => {
        try {
          const body = await readBody(req, 16 * 1024);
          json(res, 200, handlers.providerSet(JSON.parse(body) as Record<string, unknown>));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "POST /provider/test") {
      void (async () => {
        try {
          const body = await readBody(req, 16 * 1024);
          json(res, 200, await handlers.providerTest(JSON.parse(body) as Record<string, unknown>));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "GET /prompt") {
      json(res, 200, handlers.promptGet());
      return;
    }
    if (route === "GET /model-config") {
      json(res, 200, handlers.modelConfigGet());
      return;
    }
    if (route === "POST /model-config") {
      void (async () => {
        try {
          const body = await readBody(req, 4096);
          const { thinking } = JSON.parse(body) as { thinking?: string };
          if (typeof thinking !== "string") {
            json(res, 400, { error: "thinking required" });
            return;
          }
          json(res, 200, handlers.modelConfigSet(thinking));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "POST /open-dir") {
      void (async () => {
        try {
          const body = await readBody(req, 4096);
          const { kind, name } = JSON.parse(body) as { kind?: string; name?: string };
          if (typeof kind !== "string") {
            json(res, 400, { error: "kind required" });
            return;
          }
          json(res, 200, handlers.openDir(kind, typeof name === "string" ? name : undefined));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "POST /prompt") {
      void (async () => {
        try {
          const body = await readBody(req, 128 * 1024);
          const { text } = JSON.parse(body) as { text?: string };
          if (typeof text !== "string") {
            json(res, 400, { error: "text required" });
            return;
          }
          json(res, 200, handlers.promptSave(text));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }

    // 收件条目工作流（T-109 增删查的「查」：per-item 事件时间线）
    if (route === "GET /run-events") {
      const runId = url.searchParams.get("runId") ?? "";
      if (!runId) {
        json(res, 400, { error: "runId required" });
        return;
      }
      json(res, 200, { runId, events: handlers.runEvents(runId) });
      return;
    }

    // 类 SQL 查询（本地数据库：结构化过滤 + SELECT 白名单，只读）
    if (route === "GET /query") {
      const num = (k: string) => (url.searchParams.has(k) ? Number(url.searchParams.get(k)) : undefined);
      json(res, 200, {
        runs: handlers.queryRuns({
          source: url.searchParams.get("source") ?? undefined,
          status: url.searchParams.get("status") ?? undefined,
          fromMs: num("fromMs"),
          toMs: num("toMs"),
          q: url.searchParams.get("q") ?? undefined,
          limit: num("limit"),
        }),
      });
      return;
    }
    if (route === "POST /query/select") {
      void (async () => {
        try {
          const body = await readBody(req, 64 * 1024);
          const { sql } = JSON.parse(body) as { sql?: string };
          if (!sql) {
            json(res, 400, { error: "sql required" });
            return;
          }
          json(res, 200, handlers.select(sql));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }

    // 自动化任务页（T-116 内置改 CRON 口径：digestCron/monthlyCron/todoCron）
    if (route === "GET /schedule") {
      json(res, 200, handlers.scheduleGet());
      return;
    }
    if (route === "POST /schedule/builtin") {
      void (async () => {
        try {
          const body = await readBody(req, 4096);
          const patch = JSON.parse(body) as Record<string, string>;
          for (const v of Object.values(patch)) {
            if (typeof v !== "string" || !cronValid(v)) {
              json(res, 400, { error: "CRON 表达式须为五段（分 时 日 月 周）：" + String(v) });
              return;
            }
          }
          json(res, 200, handlers.builtinSet(patch));
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "POST /schedule/custom") {
      void (async () => {
        try {
          const body = await readBody(req, MAX_TEXT_BYTES + 4096);
          const p = JSON.parse(body) as { name?: string; cron?: string; prompt?: string };
          if (!p.name || !p.cron || !p.prompt) {
            json(res, 400, { error: "name/cron/prompt required" });
            return;
          }
          try {
            const task = handlers.customAdd(p.name, p.cron, p.prompt);
            json(res, 200, { accepted: true, task });
          } catch (err) {
            json(res, 400, { error: String(err) });
          }
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "POST /schedule/custom/update") {
      void (async () => {
        try {
          const body = await readBody(req, MAX_TEXT_BYTES + 4096);
          const p = JSON.parse(body) as { id?: string; patch?: Record<string, unknown> };
          if (!p.id || !p.patch) {
            json(res, 400, { error: "id/patch required" });
            return;
          }
          handlers.customUpdate(p.id, p.patch);
          json(res, 200, { ok: true });
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "POST /schedule/custom/delete") {
      void (async () => {
        try {
          const body = await readBody(req, 4096);
          const { id } = JSON.parse(body) as { id?: string };
          if (!id) {
            json(res, 400, { error: "id required" });
            return;
          }
          handlers.customDelete(id);
          json(res, 200, { ok: true });
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }

    // 删除（谁都不许改，只许删）：tombstone 追加，单删/批量皆可
    if (route === "POST /wake/delete") {
      void (async () => {
        try {
          const body = await readBody(req, 64 * 1024);
          const parsed = JSON.parse(body) as { id?: string; ids?: string[] };
          const ids = Array.isArray(parsed.ids)
            ? parsed.ids.filter((x) => typeof x === "string" && x)
            : typeof parsed.id === "string"
              ? [parsed.id]
              : [];
          if (ids.length === 0) {
            json(res, 400, { error: "id(s) required" });
            return;
          }
          const deleted = await handlers.deleteWakes(ids);
          json(res, 200, { deleted });
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }

    if (route === "POST /wake") {
      void (async () => {
        try {
          const body = await readBody(req, MAX_TEXT_BYTES + 4096);
          const parsed = JSON.parse(body) as {
            source?: string;
            text?: string;
            dedupKey?: string;
          };
          const text = typeof parsed.text === "string" ? parsed.text : "";
          if (!text.trim()) {
            json(res, 400, { error: "text required" });
            return;
          }
          if (Buffer.byteLength(text, "utf8") > MAX_TEXT_BYTES) {
            json(res, 413, { error: "text too large" });
            return;
          }
          const item = await inbox.enqueue(
            parsed.source ?? "gateway",
            text,
            undefined,
            typeof parsed.dedupKey === "string" ? parsed.dedupKey : undefined,
          );
          json(res, 200, { accepted: true, id: item.id });
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }

    // ---- chat.send（M2 视图一）：SSE 流式轮 ----
    if (route === "POST /chat") {
      void (async () => {
        try {
          const body = await readBody(req, MAX_TEXT_BYTES + 4096);
          const parsed = JSON.parse(body) as { text?: string };
          const text = typeof parsed.text === "string" ? parsed.text : "";
          if (!text.trim() || Buffer.byteLength(text, "utf8") > MAX_TEXT_BYTES) {
            json(res, 400, { error: "text required (1~64KB)" });
            return;
          }
          res.writeHead(200, {
            "content-type": "text/event-stream",
            "cache-control": "no-cache",
            connection: "keep-alive",
          });
          const onDelta = (t: string) => {
            res.write(`data: ${JSON.stringify({ type: "delta", text: t })}\n\n`);
          };
          try {
            const { reply, runId } = await handlers.chat(text, onDelta);
            res.write(`data: ${JSON.stringify({ type: "done", reply, runId })}\n\n`);
          } catch (err) {
            res.write(`data: ${JSON.stringify({ type: "error", error: String(err) })}\n\n`);
          }
          res.end();
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }

    // ---- 任务（M2 视图三）----
    if (route === "GET /tasks") {
      json(res, 200, { tasks: tasks.all() });
      return;
    }
    if (route === "POST /task/create") {
      void (async () => {
        try {
          const body = await readBody(req, MAX_TEXT_BYTES + 4096);
          const parsed = JSON.parse(body) as { title?: string; detail?: string };
          const title = (parsed.title ?? "").trim();
          if (!title) {
            json(res, 400, { error: "title required" });
            return;
          }
          const task = await tasks.create(title, (parsed.detail ?? "").trim());
          await handlers.enqueueWake(`task:${task.id}`, taskWakeText(task));
          json(res, 200, { accepted: true, task });
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }
    if (route === "POST /task/confirm") {
      void (async () => {
        try {
          const body = await readBody(req, 4096);
          const { id } = JSON.parse(body) as { id?: string };
          if (!id || !tasks.get(id)) {
            json(res, 404, { error: "task not found" });
            return;
          }
          await tasks.setStatus(id, "done");
          json(res, 200, { ok: true });
        } catch (err) {
          json(res, 400, { error: String(err) });
        }
      })();
      return;
    }

    // ---- 提问/回注（M2 延迟决策）----
    if (route === "GET /questions") {
      json(res, 200, { questions: questions.all() });
      return;
    }
    if (route === "POST /question/answer") {
      void (async () => {
        try {
          const body = await readBody(req, MAX_TEXT_BYTES + 4096);
          const { id, answer } = JSON.parse(body) as { id?: string; answer?: string };
          if (!id || typeof answer !== "string" || !answer.trim()) {
            json(res, 400, { error: "id and answer required" });
            return;
          }
          const wakeText = await questions.answer(id, answer.trim());
          if (!wakeText) {
            json(res, 404, { error: "question not found" });
            return;
          }
          await handlers.enqueueWake("answer", wakeText);
          json(res, 200, { accepted: true });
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

    // ---- 可观测性（用户知情权：收件表/调用统计/持久化事件历史）----
    // 收件表 = GAH 侧 wake 队列（桌面端 inbox.json 的投递后镜像，字段同源；
    // 投递失败场景侧车往往不在——那时本页也开不了，托盘死信角标兜底）
    // 分页条件查询（管理系统风格）：状态/来源/时间窗/文本包含四维过滤 +
    // page/pageSize 切片；待执行·执行中置顶（第一操作面），其余最新在前。
    if (route === "GET /inbox") {
      const num = (k: string) => (url.searchParams.has(k) ? Number(url.searchParams.get(k)) : undefined);
      const source = url.searchParams.get("source") ?? undefined;
      const status = url.searchParams.get("status") ?? undefined;
      const q = (url.searchParams.get("q") ?? "").trim().toLowerCase();
      const fromMs = num("fromMs");
      const toMs = num("toMs");
      const page = Math.max(num("page") ?? 1, 1);
      const pageSize = Math.min(Math.max(num("pageSize") ?? 50, 1), 200);
      const capText = (t: string) =>
        t.length > INBOX_TEXT_CAP ? t.slice(0, INBOX_TEXT_CAP) + "…[截断]" : t;
      // 来源过滤：精确匹配 + 前缀匹配（task:<id> 归入 task 一档）
      const rows = inbox.all().filter(
        (i) =>
          !i.deleted &&
          (!source || i.source === source || i.source.startsWith(source + ":")) &&
          (!status || i.status === status) &&
          (!fromMs || i.createdAtMs >= fromMs) &&
          (!toMs || i.createdAtMs <= toMs) &&
          (!q || i.text.toLowerCase().includes(q)),
      );
      const activeRank = (i: WakeItem) =>
        i.status === "pending" || i.status === "running" ? 0 : 1;
      rows.sort((a, b) => activeRank(a) - activeRank(b) || b.createdAtMs - a.createdAtMs);
      json(res, 200, {
        total: rows.length,
        page,
        pageSize,
        items: rows.slice((page - 1) * pageSize, page * pageSize).map((i) => ({
          ...i,
          text: capText(i.text),
        })),
      });
      return;
    }
    if (route === "GET /obs") {
      json(res, 200, obs ? obs.snapshot() : EMPTY_SNAPSHOT);
      return;
    }

    if (route === "GET /events") {
      res.writeHead(200, {
        "content-type": "text/event-stream",
        "cache-control": "no-cache",
        connection: "keep-alive",
      });
      res.write("retry: 3000\n\n");
      // replay=0：页面已从 /obs 拉过持久化历史，SSE 只推新事件（断线重连
      // 同 URL 也不会重放——EventSource 重连走同一 query）
      if (url.searchParams.get("replay") !== "0") {
        for (const evt of feed.recent(SSE_REPLAY)) {
          res.write(`data: ${JSON.stringify(evt)}\n\n`);
        }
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
