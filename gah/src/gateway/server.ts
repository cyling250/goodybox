// ============================================================
// HTTP 控制面（蓝图 §3 src/gateway）：M2 起七组端点逐步落位——
//   M0: wake/feed/events/health
//   M2: chat（SSE 流式）/task（create·list·confirm）/question（list·answer）
// 仅绑 127.0.0.1，单 token 鉴权（/health 豁免——看门狗探活与孤儿探测
// 不需要 token）。
// 批 5 重构（行为等价，基准 = test/gateway.test.ts 全部用例）：路由注册
// 表化——43 条端点集中登记于 buildRoutes，通用分发器统一处理 token 鉴权
// （timingSafeEqual 常量时间比较）、POST 读体＋JSON.parse、错误响应形态。
// ============================================================

import { execFile } from "node:child_process";
import http from "node:http";
import { randomBytes, timingSafeEqual } from "node:crypto";
import { mkdirSync, readFileSync, renameSync, writeFileSync } from "node:fs";
import os from "node:os";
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

// ---- 网页主题（网页改造批）：桌面端颜色模式+四方向配色由 GahModule 写
// GAH_HOME/ui-theme.json，网页启动经 GET /ui/theme 拉取。GAH_HOME 解析同
// main.ts（env 注入，缺省 ~/.gah）；每请求现读（设置变更即热跟随）；文件
// 缺失/坏档/字段非法逐项落深色默认（现网默认色，网页侧不另做校验）。----
const DEFAULT_THEME = {
  mode: "dark",
  accent: "#5b93ff",
  accentHover: "#79a6ff",
  accentSoft: "rgba(91,147,255,.18)",
  accentStrong: "#416fdc",
  accentStrongHover: "#3d6ce0",
  onAccent: "#ffffff",
  // T-147 中性族缺省空串：网页端 typeof 检查回退 CSS 写死值
  bg: "",
  panel: "",
  panelHover: "",
  subtle: "",
  line: "",
  divider: "",
  fg: "",
  dim: "",
  dim2: "",
  hover: "",
  ctrl: "",
  ctrlBorder: "",
  err: "",
  ok: "",
};

function readUiTheme(): Record<string, string> {
  try {
    const home = process.env.GAH_HOME || path.join(os.homedir(), ".gah");
    const parsed = JSON.parse(readFileSync(path.join(home, "ui-theme.json"), "utf8")) as Record<string, unknown>;
    const str = (v: unknown, fallback: string) => (typeof v === "string" && v ? v : fallback);
    return {
      mode: parsed.mode === "light" ? "light" : "dark",
      accent: str(parsed.accent, DEFAULT_THEME.accent),
      accentHover: str(parsed.accentHover, DEFAULT_THEME.accentHover),
      accentSoft: str(parsed.accentSoft, DEFAULT_THEME.accentSoft),
      accentStrong: str(parsed.accentStrong, DEFAULT_THEME.accentStrong),
      accentStrongHover: str(parsed.accentStrongHover, DEFAULT_THEME.accentStrongHover),
      onAccent: str(parsed.onAccent, DEFAULT_THEME.onAccent),
      // T-147：中性色族透传（四方向主题全量下发，网页整体随主题着色）；
      // 旧 ui-theme.json 无这些字段时落空串，网页端 typeof 检查自动回退
      bg: str(parsed.bg, ""),
      panel: str(parsed.panel, ""),
      panelHover: str(parsed.panelHover, ""),
      subtle: str(parsed.subtle, ""),
      line: str(parsed.line, ""),
      divider: str(parsed.divider, ""),
      fg: str(parsed.fg, ""),
      dim: str(parsed.dim, ""),
      dim2: str(parsed.dim2, ""),
      hover: str(parsed.hover, ""),
      ctrl: str(parsed.ctrl, ""),
      ctrlBorder: str(parsed.ctrlBorder, ""),
      err: str(parsed.err, ""),
      ok: str(parsed.ok, ""),
    };
  } catch {
    return { ...DEFAULT_THEME };
  }
}

// ---- 内置域 CLI（goodybox-cli 直调口径）：网页「内部工具」管理面两端点
// （GET /cli/tools 清单透传 + POST /cli/toggle 门禁开关）。门禁状态存 GAH 家
// ui-cli-tools.json 的 disabled 数组（已停用工具的短名，即剥掉 goodybox_ 前缀；
// 文件缺失=全部启用），CLI 每次调用现读该文件，网关只负责写。----

/** spawn goodybox-cli 的超时守护（卡死的假 CLI/真 CLI 都不许拖住网关请求） */
const CLI_TIMEOUT_MS = 5000;

function cliHome(): string {
  return process.env.GAH_HOME || path.join(os.homedir(), ".gah");
}

/** goodybox_ 全名 → 短名（无前缀原样返回；开关落盘一律用短名） */
function cliShortName(name: string): string {
  return name.startsWith("goodybox_") ? name.slice("goodybox_".length) : name;
}

/** spawn GOODYBOX_CLI tools → 解析后的 JSON 数组。未设环境变量/超时/非零退出/
 * 坏输出一律抛错，由路由层转 503。cwd 取 GAH 家：与门禁文件同源目录，CLI 侧
 * 相对路径解析有稳定落点。 */
async function cliToolsList(): Promise<unknown> {
  const exe = process.env.GOODYBOX_CLI;
  if (!exe) throw new Error("GOODYBOX_CLI 未设置（侧车环境变量缺失）");
  const stdout = await new Promise<string>((resolve, reject) => {
    execFile(exe, ["tools"], { timeout: CLI_TIMEOUT_MS, windowsHide: true, cwd: cliHome() }, (err, out, stderr) => {
      if (err) reject(new Error(`goodybox-cli tools 失败：${String(stderr || err.message).slice(0, 300)}`));
      else resolve(String(out));
    });
  });
  let parsed: unknown;
  try {
    parsed = JSON.parse(stdout);
  } catch {
    throw new Error("goodybox-cli tools 输出不是合法 JSON");
  }
  if (!Array.isArray(parsed)) throw new Error("goodybox-cli tools 输出不是 JSON 数组");
  return parsed;
}

/** ui-cli-tools.json 读改写：disabled 数组按开关增删（true 移除/false 加入，
 * 幂等不重复），未知字段原样保留。缺失/坏档视为全启用并以此为基础写回（自愈）。
 * 原子写：同目录 tmp 落盘后 rename 替换（Windows MoveFileEx REPLACE_EXISTING）。 */
function writeCliToggle(short: string, enabled: boolean): { ok: true; name: string; enabled: boolean } {
  const file = path.join(cliHome(), "ui-cli-tools.json");
  mkdirSync(cliHome(), { recursive: true });
  let doc: Record<string, unknown> = {};
  try {
    const parsed: unknown = JSON.parse(readFileSync(file, "utf8"));
    if (parsed && typeof parsed === "object" && !Array.isArray(parsed)) {
      doc = parsed as Record<string, unknown>;
    }
  } catch { /* 缺失/坏档 → 从空档案重建 */ }
  const disabled = Array.isArray(doc.disabled)
    ? (doc.disabled as unknown[]).filter((x): x is string => typeof x === "string")
    : [];
  const next = enabled
    ? disabled.filter((x) => x !== short)
    : disabled.includes(short) ? disabled : [...disabled, short];
  const tmp = `${file}.tmp`;
  writeFileSync(tmp, JSON.stringify({ ...doc, disabled: next }, null, 2) + "\n");
  renameSync(tmp, file);
  return { ok: true, name: short, enabled };
}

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
  /** 个人防退化记忆治理与 4 文件夹工作区（可选钩子，兼容既有单测 stub） */
  memoryRead?(name: string): Record<string, unknown>;
  memorySave?(name: string, content: string): Record<string, unknown>;
  memoryPin?(rule: string): Record<string, unknown>;
  memoryArchive?(name: string): Record<string, unknown>;
  memorySnapshots?(): { snapshots: string[] };
  memoryRollback?(stamp: string): Record<string, unknown>;
  workspaceList?(): Record<string, unknown>;
  workspaceRead?(folder: string, name: string): Record<string, unknown>;
  workspaceSave?(folder: string, name: string, content: string): Record<string, unknown>;
  workspaceMove?(fromFolder: string, name: string, toFolder: string): Record<string, unknown>;
  knowledgeSearch?(q: string): { hits: unknown[] };
  /** Windows Always-On 个人智能守护（开关配置、近期动态与本地事件接入） */
  alwaysOnGet?(): Record<string, unknown>;
  alwaysOnSet?(patch: Record<string, unknown>): Record<string, unknown>;
  alwaysOnEvent?(ev: Record<string, unknown>): Promise<Record<string, unknown>>;
  /** Pi 风格分支会话树与轻量 Hooks 查询 */
  chatHistory?(): Record<string, unknown>;
  chatBranches?(): Record<string, unknown>;
  chatBranch?(keepUserTurns: number, label?: string): Promise<Record<string, unknown>>;
  chatCheckout?(branchId: string): Promise<Record<string, unknown>>;
  hooksList?(): Promise<Record<string, unknown>>;
  hookPresetToggle?(presetId: string, enabled: boolean): Promise<Record<string, unknown>>;
  customRunNow?(id: string): Promise<Record<string, unknown>>;
  workspaceClip?(input: { title?: string; url?: string; content?: string; folder?: string }): Promise<Record<string, unknown>>;
  workspaceImport?(input: { fileName: string; content: string; folder?: string }): Record<string, unknown>;
  meetingStatus?(): Record<string, unknown>;
  meetingRecord?(action: "start" | "stop"): Record<string, unknown>;
  meetingTranscribe?(fileName: string): Promise<Record<string, unknown>>;
  meetingSummarize?(title: string, transcript: string): Promise<Record<string, unknown>>;
  /** 技能清单（T-115：含逐项启用状态与技能根目录） */
  skillsList(): Record<string, unknown>;
  /** 技能刷新（重扫 skills/ 目录） */
  skillsRefresh(): Promise<Record<string, unknown>>;
  /** 技能 SKILL.md 全文（T-115 查看技能） */
  skillContent(name: string): { content: string };
  /** 技能逐项开关（关=不注入提示词装配） */
  toggleSkill(name: string, enabled: boolean): { ok: boolean };
  /** MCP 清单（goodybox-cli 切换：servers=用户自定义，内置九模块已删） */
  mcpList(): Record<string, unknown>;
  /** MCP 工具逐项开关（关=不进模型工具面） */
  toggleTool(name: string, enabled: boolean): { ok: boolean };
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
  /** 自动化任务页（内置间隔+启停 + 用户自定义清单） */
  scheduleGet(): { builtin: Record<string, unknown>; custom: unknown[] };
  builtinSet(patch: Record<string, unknown>): { written: boolean; builtin: Record<string, unknown> };
  customAdd(name: string, cron: string, prompt: string): { id: string };
  customUpdate(id: string, patch: Record<string, unknown>): void;
  customDelete(id: string): void;
  /** 用量与费用面板（批 3）：days 天逐日 token 三分+估价+按 kind 占比、
   *  今日已用与预算、现行价表（GET /usage/daily?days=N） */
  usageDaily(days: number): Record<string, unknown>;
  /** 做梦（批 4）：手动触发一轮记忆整备（串行链后台跑，报告经 status 看） */
  dreamRun(): { ok: boolean; error?: string };
  /** 做梦状态：开关/游标/上次运行/积压/最近报告 */
  dreamStatus(): Record<string, unknown>;
  /** 做梦报告全文（文件名过 safeName） */
  dreamReport(file: string): { ok: boolean; report?: unknown; error?: string };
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
        // 超限只 pause 不销毁（R5-12）：此前 destroy() 使分发器 catch 里的
        // json(res,400) 写在已断 socket 上，客户端只见连接重置拿不到结构化
        // 400。pause 后 socket 仍可写，由 dispatch catch 写出 400；未消费完
        // 的请求体让 Node 在响应结束后自行关闭连接（不进 keep-alive 复用）。
        // SSE 路由不受影响——bodyLimit==null 根本不经 readBody
        req.pause();
        reject(new Error("body too large"));
        return;
      }
      chunks.push(c);
    });
    req.on("end", () => resolve(Buffer.concat(chunks).toString("utf8")));
    req.on("error", reject);
  });
}

// ---- token 鉴权（批 5：常量时间比较）。长度不等先短路——timingSafeEqual
// 对不等长输入会抛；长度本身泄漏可接受。token 仍经 Bearer 头/URL query 传
// 递，传递方式不动（网页捕获流程依赖）。----
function tokenMatches(given: string, expected: string): boolean {
  const a = Buffer.from(given, "utf8");
  const b = Buffer.from(expected, "utf8");
  return a.length === b.length && timingSafeEqual(a, b);
}

// ---- 文件名白名单（批 5 加固，R5-11 再加固）：单段纯名字。在既有「拒
// / \ ..」之上拒：①含冒号一律拒（盘符 C:name / NTFS ADS file:stream 形态）；
// ②Windows 保留设备名拒（按扩展名前的主干判断，大小写不敏感）；③控制符
// （\u0000-\u001f，含 \t \n 等）——落在 Windows 文件名合法集外，落盘后在
// 资源管理器里不可见不可操作；④尾点/尾空格结尾——Win32 命名空间落盘时剥
// 除尾点尾空格（"a." 实得 "a"），登记名与实得名不对称，且可借「合法后缀+尾
// 空格」绕扩展名黑名单；⑤trim 后为空（纯空白名，同落不进合法文件名）。
// 注：main.ts 装配侧同名校验批 6 拆分时收敛到此实现，本批不动 main.ts。----
const WINDOWS_RESERVED_STEMS = new Set([
  "CON", "PRN", "AUX", "NUL",
  "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
  "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9",
]);

export function safeName(name: string): string | null {
  if (!name || name.includes("/") || name.includes("\\") || name.includes("..")) return null;
  if (name.includes(":")) return null; // 盘符（C:name）/ NTFS ADS（file:stream）
  if (WINDOWS_RESERVED_STEMS.has(name.split(".")[0].toUpperCase())) return null;
  if (/[\u0000-\u001f]/.test(name)) return null; // 控制符：Windows 文件名合法集外
  if (/([. ]+)$/.test(name)) return null; // 尾点/尾空格：Win32 落盘剥除，登记名≠实得名
  if (!name.trim()) return null; // 纯空白
  return name;
}

// ---- 路由注册表（批 5）。匹配语义与旧 if-链逐点一致：`METHOD pathname`
// 精确匹配（URL 构造已剥 query string），无前缀匹配端点；鉴权豁免仅
// / 与 /health（auth:false），未匹配路径同样先鉴权（坏 token 打未知路径
// 回 401 而非 404，旧口径如此）。bodyLimit：POST 读体字节上限，null=该
// 端点不读体（显式标注，仅 /skills/refresh）；GET 一律不读体。----

export interface RouteContext {
  req: http.IncomingMessage;
  res: http.ServerResponse;
  /** 已剥 query 的 URL（匹配按 pathname；参数取 searchParams） */
  url: URL;
  /** POST 且 bodyLimit 非 null 时为 JSON.parse 后的请求体；否则 undefined */
  body?: unknown;
}

export interface GatewayRoute {
  method: "GET" | "POST";
  path: string;
  /** token 鉴权；豁免仅 / 与 /health */
  auth: boolean;
  /** POST 读体上限（字节）；null=不读体（显式标注）；GET 恒 null */
  bodyLimit: number | null;
  handler: (ctx: RouteContext) => void | Promise<void>;
}

export interface RouteDeps {
  feed: Feed;
  inbox: WakeInbox;
  tasks: TaskStore;
  questions: QuestionStore;
  /** 可观测性快照源（工具统计/调度统计/持久化事件回放）；缺省回空快照 */
  obs?: ObsLog;
  handlers: GatewayHandlers;
}

export function buildRoutes(deps: RouteDeps): GatewayRoute[] {
  const { feed, inbox, tasks, questions, handlers } = deps;
  const obs = deps.obs;
  return [
    // 三视图单页（M2 视图宿主）：页面本身零数据，API 各自带 token 鉴权
    {
      method: "GET", path: "/", auth: false, bodyLimit: null,
      handler: ({ res }) => {
        try {
          const html = readFileSync(path.join(WEB_DIR, "index.html"));
          res.writeHead(200, { "content-type": "text/html; charset=utf-8" });
          res.end(html);
        } catch {
          json(res, 404, { error: "web ui not found" });
        }
      },
    },
    // 探活豁免鉴权（无信息量）
    {
      method: "GET", path: "/health", auth: false, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, { ok: true });
      },
    },

    // 网页主题（网页自身用）：鉴权跟随页面其他 fetch 的现状（api() 带
    // Bearer token），路由表口径不变
    {
      method: "GET", path: "/ui/theme", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, readUiTheme());
      },
    },

    // 状态看板（用户知情权：队列/排定/任务/记忆）
    {
      method: "GET", path: "/status", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, handlers.status());
      },
    },
    // 用量与费用面板（批 3）：逐日 token 三分+估价+按 kind 占比、今日与预算
    {
      method: "GET", path: "/usage/daily", auth: true, bodyLimit: null,
      handler: ({ res, url }) => {
        const days = Math.min(Math.max(Number(url.searchParams.get("days")) || 7, 1), 30);
        json(res, 200, handlers.usageDaily(days));
      },
    },
    // ---- 做梦（批 4）：手动触发 / 状态 / 报告 ----
    {
      method: "POST", path: "/dream/run", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, handlers.dreamRun());
      },
    },
    {
      method: "GET", path: "/dream/status", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, handlers.dreamStatus());
      },
    },
    {
      method: "GET", path: "/dream/report", auth: true, bodyLimit: null,
      handler: ({ res, url }) => {
        const file = url.searchParams.get("file") ?? "";
        const safe = safeName(file);
        if (!safe) {
          json(res, 400, { error: "file 非法（须为单段纯文件名）" });
          return;
        }
        json(res, 200, handlers.dreamReport(safe));
      },
    },
    // ---- 七栏目管理面（T-115）：上下文管理/技能/MCP/个性化提示词 ----
    {
      method: "GET", path: "/context", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, handlers.contextList());
      },
    },
    {
      method: "POST", path: "/context/delete", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        const { kind, key } = body as { kind?: string; key?: string };
        if (!kind || typeof key !== "string") {
          json(res, 400, { error: "kind/key required" });
          return;
        }
        json(res, 200, handlers.contextDelete(kind, key));
      },
    },
    {
      method: "POST", path: "/context/inject", auth: true, bodyLimit: MAX_TEXT_BYTES + 4096,
      handler: ({ res, body }) => {
        const { text } = body as { text?: string };
        if (typeof text !== "string") {
          json(res, 400, { error: "text required" });
          return;
        }
        json(res, 200, handlers.contextInject(text));
      },
    },
    // ---- 个人透明记忆治理 & 防乱 4 文件夹工作区 ----
    {
      method: "GET", path: "/memory/read", auth: true, bodyLimit: null,
      handler: ({ res, url }) => {
        if (!handlers.memoryRead) { json(res, 501, { error: "not enabled" }); return; }
        json(res, 200, handlers.memoryRead(url.searchParams.get("name") ?? ""));
      },
    },
    {
      method: "POST", path: "/memory/save", auth: true, bodyLimit: 192 * 1024,
      handler: ({ res, body }) => {
        if (!handlers.memorySave) { json(res, 501, { error: "not enabled" }); return; }
        const { name, content } = body as { name?: string; content?: string };
        if (typeof name !== "string" || typeof content !== "string") {
          json(res, 400, { error: "name/content required" }); return;
        }
        json(res, 200, handlers.memorySave(name, content));
      },
    },
    {
      method: "POST", path: "/memory/pin", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        if (!handlers.memoryPin) { json(res, 501, { error: "not enabled" }); return; }
        const { rule } = body as { rule?: string };
        if (typeof rule !== "string") { json(res, 400, { error: "rule required" }); return; }
        json(res, 200, handlers.memoryPin(rule));
      },
    },
    {
      method: "POST", path: "/memory/archive", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        if (!handlers.memoryArchive) { json(res, 501, { error: "not enabled" }); return; }
        const { name } = body as { name?: string };
        if (typeof name !== "string") { json(res, 400, { error: "name required" }); return; }
        json(res, 200, handlers.memoryArchive(name));
      },
    },
    {
      method: "GET", path: "/memory/snapshots", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, handlers.memorySnapshots ? handlers.memorySnapshots() : { snapshots: [] });
      },
    },
    {
      method: "POST", path: "/memory/rollback", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        if (!handlers.memoryRollback) { json(res, 501, { error: "not enabled" }); return; }
        const { stamp } = body as { stamp?: string };
        if (typeof stamp !== "string") { json(res, 400, { error: "stamp required" }); return; }
        json(res, 200, handlers.memoryRollback(stamp));
      },
    },
    {
      method: "GET", path: "/workspace", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        if (!handlers.workspaceList) { json(res, 501, { error: "not enabled" }); return; }
        json(res, 200, handlers.workspaceList());
      },
    },
    {
      method: "GET", path: "/workspace/read", auth: true, bodyLimit: null,
      handler: ({ res, url }) => {
        if (!handlers.workspaceRead) { json(res, 501, { error: "not enabled" }); return; }
        json(res, 200, handlers.workspaceRead(url.searchParams.get("folder") ?? "", url.searchParams.get("name") ?? ""));
      },
    },
    {
      method: "POST", path: "/workspace/save", auth: true, bodyLimit: 192 * 1024,
      handler: ({ res, body }) => {
        if (!handlers.workspaceSave) { json(res, 501, { error: "not enabled" }); return; }
        const { folder, name, content } = body as { folder?: string; name?: string; content?: string };
        if (typeof folder !== "string" || typeof name !== "string" || typeof content !== "string") {
          json(res, 400, { error: "folder/name/content required" }); return;
        }
        json(res, 200, handlers.workspaceSave(folder, name, content));
      },
    },
    {
      method: "POST", path: "/workspace/move", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        if (!handlers.workspaceMove) { json(res, 501, { error: "not enabled" }); return; }
        const { fromFolder, name, toFolder } = body as { fromFolder?: string; name?: string; toFolder?: string };
        if (typeof fromFolder !== "string" || typeof name !== "string" || typeof toFolder !== "string") {
          json(res, 400, { error: "fromFolder/name/toFolder required" }); return;
        }
        json(res, 200, handlers.workspaceMove(fromFolder, name, toFolder));
      },
    },
    {
      method: "GET", path: "/knowledge/search", auth: true, bodyLimit: null,
      handler: ({ res, url }) => {
        if (!handlers.knowledgeSearch) { json(res, 501, { error: "not enabled" }); return; }
        json(res, 200, handlers.knowledgeSearch(url.searchParams.get("q") ?? ""));
      },
    },
    {
      method: "GET", path: "/skills", auth: true, bodyLimit: null,
      handler: async ({ res }) => {
        json(res, 200, await handlers.skillsList());
      },
    },
    {
      method: "POST", path: "/skills/refresh", auth: true,
      bodyLimit: null, // 既有口径：本端点不读体
      handler: async ({ res }) => {
        json(res, 200, await handlers.skillsRefresh());
      },
    },
    {
      method: "GET", path: "/skill-content", auth: true, bodyLimit: null,
      handler: ({ res, url }) => {
        const name = url.searchParams.get("name") ?? "";
        if (!name) {
          json(res, 400, { error: "name required" });
          return;
        }
        json(res, 200, handlers.skillContent(name));
      },
    },
    {
      method: "POST", path: "/skills/toggle", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        const { name, enabled } = body as { name?: string; enabled?: boolean };
        if (!name || typeof enabled !== "boolean") {
          json(res, 400, { error: "name/enabled required" });
          return;
        }
        json(res, 200, handlers.toggleSkill(name, enabled));
      },
    },
    {
      method: "GET", path: "/mcp", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, handlers.mcpList());
      },
    },
    {
      method: "POST", path: "/mcp/toggle", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        const { name, enabled } = body as { name?: string; enabled?: boolean };
        if (!name || typeof enabled !== "boolean") {
          json(res, 400, { error: "name/enabled required" });
          return;
        }
        json(res, 200, handlers.toggleTool(name, enabled));
      },
    },
    // ---- MCP 管理面（goodybox-cli 切换）：用户自定义 server CRUD ----
    {
      method: "POST", path: "/mcp/servers", auth: true, bodyLimit: 16 * 1024,
      handler: async ({ res, body }) => {
        const p = body as { name?: string } & Record<string, unknown>;
        if (!p.name || typeof p.name !== "string") {
          json(res, 400, { error: "name required" });
          return;
        }
        json(res, 200, await handlers.mcpServerUpsert(p.name, p));
      },
    },
    {
      method: "POST", path: "/mcp/servers/delete", auth: true, bodyLimit: 4096,
      handler: async ({ res, body }) => {
        const { name } = body as { name?: string };
        if (!name || typeof name !== "string") {
          json(res, 400, { error: "name required" });
          return;
        }
        json(res, 200, await handlers.mcpServerDelete(name));
      },
    },
    // ---- 内置域 CLI 门禁（网页「内部工具」管理面）：清单透传 + disabled 开关。
    // 清单失败是依赖侧故障（CLI 缺失/卡死/坏输出）而非请求错，回 503 而非 400。----
    {
      method: "GET", path: "/cli/tools", auth: true, bodyLimit: null,
      handler: async ({ res }) => {
        try {
          json(res, 200, await cliToolsList());
        } catch (err) {
          json(res, 503, { error: err instanceof Error ? err.message : String(err) });
        }
      },
    },
    {
      method: "POST", path: "/cli/toggle", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        const { name, enabled } = body as { name?: string; enabled?: boolean };
        const short = typeof name === "string" ? cliShortName(name.trim()) : "";
        if (!short || typeof enabled !== "boolean") {
          json(res, 400, { error: "name/enabled required" });
          return;
        }
        json(res, 200, writeCliToggle(short, enabled));
      },
    },
    // ---- 模型 API（T-120 智能体设置页唯一编辑口）----
    {
      method: "GET", path: "/provider", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, handlers.providerGet());
      },
    },
    {
      method: "POST", path: "/provider", auth: true, bodyLimit: 16 * 1024,
      handler: ({ res, body }) => {
        json(res, 200, handlers.providerSet(body as Record<string, unknown>));
      },
    },
    {
      method: "POST", path: "/provider/test", auth: true, bodyLimit: 16 * 1024,
      handler: async ({ res, body }) => {
        json(res, 200, await handlers.providerTest(body as Record<string, unknown>));
      },
    },
    {
      method: "GET", path: "/prompt", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, handlers.promptGet());
      },
    },
    {
      method: "GET", path: "/model-config", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, handlers.modelConfigGet());
      },
    },
    {
      method: "POST", path: "/model-config", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        const { thinking } = body as { thinking?: string };
        if (typeof thinking !== "string") {
          json(res, 400, { error: "thinking required" });
          return;
        }
        json(res, 200, handlers.modelConfigSet(thinking));
      },
    },
    {
      method: "POST", path: "/open-dir", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        const { kind, name } = body as { kind?: string; name?: string };
        if (typeof kind !== "string") {
          json(res, 400, { error: "kind required" });
          return;
        }
        json(res, 200, handlers.openDir(kind, typeof name === "string" ? name : undefined));
      },
    },
    {
      method: "POST", path: "/prompt", auth: true, bodyLimit: 128 * 1024,
      handler: ({ res, body }) => {
        const { text } = body as { text?: string };
        if (typeof text !== "string") {
          json(res, 400, { error: "text required" });
          return;
        }
        json(res, 200, handlers.promptSave(text));
      },
    },

    // 收件条目工作流（T-109 增删查的「查」：per-item 事件时间线）
    {
      method: "GET", path: "/run-events", auth: true, bodyLimit: null,
      handler: ({ res, url }) => {
        const runId = url.searchParams.get("runId") ?? "";
        if (!runId) {
          json(res, 400, { error: "runId required" });
          return;
        }
        json(res, 200, { runId, events: handlers.runEvents(runId) });
      },
    },

    // 类 SQL 查询（本地数据库：结构化过滤 + SELECT 白名单，只读）
    {
      method: "GET", path: "/query", auth: true, bodyLimit: null,
      handler: ({ res, url }) => {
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
      },
    },
    {
      method: "POST", path: "/query/select", auth: true, bodyLimit: 64 * 1024,
      handler: ({ res, body }) => {
        const { sql } = body as { sql?: string };
        if (!sql) {
          json(res, 400, { error: "sql required" });
          return;
        }
        json(res, 200, handlers.select(sql));
      },
    },

    // 自动化任务页（T-116 内置改 CRON 口径：digestCron/monthlyCron/todoCron）
    {
      method: "GET", path: "/schedule", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, handlers.scheduleGet());
      },
    },
    {
      method: "GET", path: "/alwayson", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        if (!handlers.alwaysOnGet) { json(res, 501, { error: "not implemented" }); return; }
        json(res, 200, handlers.alwaysOnGet());
      },
    },
    {
      method: "POST", path: "/alwayson", auth: true, bodyLimit: 16 * 1024,
      handler: ({ res, body }) => {
        if (!handlers.alwaysOnSet) { json(res, 501, { error: "not implemented" }); return; }
        const patch = (body && typeof body === "object" ? body : {}) as Record<string, unknown>;
        json(res, 200, handlers.alwaysOnSet(patch));
      },
    },
    {
      method: "POST", path: "/alwayson/event", auth: true, bodyLimit: 32 * 1024,
      handler: async ({ res, body }) => {
        if (!handlers.alwaysOnEvent) { json(res, 501, { error: "not implemented" }); return; }
        const ev = (body && typeof body === "object" ? body : {}) as Record<string, unknown>;
        const valid = new Set([
          "morning_brief",
          "lock_dream",
          "focus_review",
          "weekly_review",
          "file_landed",
          "clipboard_saved",
          "dnd_deferred",
        ]);
        if (typeof ev.type !== "string" || !valid.has(ev.type)) {
          json(res, 400, { error: "invalid alwayson event type" });
          return;
        }
        json(res, 200, await handlers.alwaysOnEvent(ev));
      },
    },
    {
      method: "GET", path: "/chat/history", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        if (!handlers.chatHistory) { json(res, 501, { error: "not implemented" }); return; }
        json(res, 200, handlers.chatHistory());
      },
    },
    {
      method: "POST", path: "/schedule/custom/run", auth: true, bodyLimit: 4096,
      handler: async ({ res, body }) => {
        if (!handlers.customRunNow) { json(res, 501, { error: "not implemented" }); return; }
        const { id } = (body && typeof body === "object" ? body : {}) as { id?: string };
        if (!id) { json(res, 400, { error: "id required" }); return; }
        json(res, 200, await handlers.customRunNow(id));
      },
    },
    {
      method: "POST", path: "/workspace/clip", auth: true, bodyLimit: 256 * 1024,
      handler: async ({ res, body }) => {
        if (!handlers.workspaceClip) { json(res, 501, { error: "not implemented" }); return; }
        const b = (body && typeof body === "object" ? body : {}) as {
          title?: string; url?: string; content?: string; folder?: string;
        };
        json(res, 200, await handlers.workspaceClip(b));
      },
    },
    {
      method: "POST", path: "/workspace/import", auth: true, bodyLimit: 512 * 1024,
      handler: ({ res, body }) => {
        if (!handlers.workspaceImport) { json(res, 501, { error: "not implemented" }); return; }
        const b = (body && typeof body === "object" ? body : {}) as {
          fileName?: string; content?: string; folder?: string;
        };
        json(res, 200, handlers.workspaceImport({
          fileName: String(b.fileName ?? ""),
          content: String(b.content ?? ""),
          folder: typeof b.folder === "string" ? b.folder : undefined,
        }));
      },
    },
    {
      method: "GET", path: "/meeting/status", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        if (!handlers.meetingStatus) { json(res, 501, { error: "not implemented" }); return; }
        json(res, 200, handlers.meetingStatus());
      },
    },
    {
      method: "POST", path: "/meeting/record", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        if (!handlers.meetingRecord) { json(res, 501, { error: "not implemented" }); return; }
        const action = (body as { action?: string })?.action;
        if (action !== "start" && action !== "stop") {
          json(res, 400, { error: "action must be start or stop" });
          return;
        }
        json(res, 200, handlers.meetingRecord(action));
      },
    },
    {
      method: "POST", path: "/meeting/transcribe", auth: true, bodyLimit: 4096,
      handler: async ({ res, body }) => {
        if (!handlers.meetingTranscribe) { json(res, 501, { error: "not implemented" }); return; }
        const fileName = String((body as { fileName?: string })?.fileName ?? "");
        json(res, 200, await handlers.meetingTranscribe(fileName));
      },
    },
    {
      method: "POST", path: "/meeting/summarize", auth: true, bodyLimit: 512 * 1024,
      handler: async ({ res, body }) => {
        if (!handlers.meetingSummarize) { json(res, 501, { error: "not implemented" }); return; }
        const b = (body && typeof body === "object" ? body : {}) as { title?: string; transcript?: string };
        json(res, 200, await handlers.meetingSummarize(String(b.title ?? ""), String(b.transcript ?? "")));
      },
    },
    {
      method: "POST", path: "/hooks/preset", auth: true, bodyLimit: 4096,
      handler: async ({ res, body }) => {
        if (!handlers.hookPresetToggle) { json(res, 501, { error: "not implemented" }); return; }
        const b = (body && typeof body === "object" ? body : {}) as { id?: string; enabled?: boolean };
        if (!b.id || typeof b.enabled !== "boolean") {
          json(res, 400, { error: "id and boolean enabled required" });
          return;
        }
        json(res, 200, await handlers.hookPresetToggle(b.id, b.enabled));
      },
    },
    {
      method: "GET", path: "/chat/branches", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        if (!handlers.chatBranches) { json(res, 501, { error: "not implemented" }); return; }
        json(res, 200, handlers.chatBranches());
      },
    },
    {
      method: "POST", path: "/chat/branch", auth: true, bodyLimit: 4096,
      handler: async ({ res, body }) => {
        if (!handlers.chatBranch) { json(res, 501, { error: "not implemented" }); return; }
        const b = (body && typeof body === "object" ? body : {}) as { keepUserTurns?: number; label?: string };
        const keep = typeof b.keepUserTurns === "number" && Number.isFinite(b.keepUserTurns) ? b.keepUserTurns : 0;
        json(res, 200, await handlers.chatBranch(keep, typeof b.label === "string" ? b.label : undefined));
      },
    },
    {
      method: "POST", path: "/chat/checkout", auth: true, bodyLimit: 4096,
      handler: async ({ res, body }) => {
        if (!handlers.chatCheckout) { json(res, 501, { error: "not implemented" }); return; }
        const b = (body && typeof body === "object" ? body : {}) as { branchId?: string };
        if (!b.branchId) { json(res, 400, { error: "branchId required" }); return; }
        json(res, 200, await handlers.chatCheckout(b.branchId));
      },
    },
    {
      method: "GET", path: "/hooks", auth: true, bodyLimit: null,
      handler: async ({ res }) => {
        if (!handlers.hooksList) { json(res, 501, { error: "not implemented" }); return; }
        json(res, 200, await handlers.hooksList());
      },
    },
    {
      method: "POST", path: "/schedule/builtin", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        const patch = body as Record<string, unknown>;
        // CRON 字段逐个校验；paused 数组仅收 digest/monthly 子集（T-147 启停）
        for (const [k, v] of Object.entries(patch)) {
          if (k === "paused") {
            if (!Array.isArray(v) || v.some((x) => x !== "digest" && x !== "monthly")) {
              json(res, 400, { error: "paused 须为 digest/monthly 的子集" });
              return;
            }
            continue;
          }
          if (typeof v !== "string" || !cronValid(v)) {
            json(res, 400, { error: "CRON 表达式须为五段（分 时 日 月 周）：" + String(v) });
            return;
          }
        }
        json(res, 200, handlers.builtinSet(patch));
      },
    },
    {
      method: "POST", path: "/schedule/custom", auth: true, bodyLimit: MAX_TEXT_BYTES + 4096,
      handler: ({ res, body }) => {
        const p = body as { name?: string; cron?: string; prompt?: string };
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
      },
    },
    {
      method: "POST", path: "/schedule/custom/update", auth: true, bodyLimit: MAX_TEXT_BYTES + 4096,
      handler: ({ res, body }) => {
        const p = body as { id?: string; patch?: Record<string, unknown> };
        if (!p.id || !p.patch) {
          json(res, 400, { error: "id/patch required" });
          return;
        }
        handlers.customUpdate(p.id, p.patch);
        json(res, 200, { ok: true });
      },
    },
    {
      method: "POST", path: "/schedule/custom/delete", auth: true, bodyLimit: 4096,
      handler: ({ res, body }) => {
        const { id } = body as { id?: string };
        if (!id) {
          json(res, 400, { error: "id required" });
          return;
        }
        handlers.customDelete(id);
        json(res, 200, { ok: true });
      },
    },

    // 删除（谁都不许改，只许删）：tombstone 追加，单删/批量皆可
    {
      method: "POST", path: "/wake/delete", auth: true, bodyLimit: 64 * 1024,
      handler: async ({ res, body }) => {
        const parsed = body as { id?: string; ids?: string[] };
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
      },
    },

    {
      method: "POST", path: "/wake", auth: true, bodyLimit: MAX_TEXT_BYTES + 4096,
      handler: async ({ res, body }) => {
        const parsed = body as {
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
      },
    },

    // ---- chat.send（M2 视图一）：SSE 流式轮 ----
    {
      method: "POST", path: "/chat", auth: true, bodyLimit: MAX_TEXT_BYTES + 4096,
      handler: async ({ res, body }) => {
        const parsed = body as { text?: string };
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
      },
    },

    // ---- 任务（M2 视图三）----
    {
      method: "GET", path: "/tasks", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, { tasks: tasks.all() });
      },
    },
    {
      method: "POST", path: "/task/create", auth: true, bodyLimit: MAX_TEXT_BYTES + 4096,
      handler: async ({ res, body }) => {
        const parsed = body as { title?: string; detail?: string };
        const title = (parsed.title ?? "").trim();
        if (!title) {
          json(res, 400, { error: "title required" });
          return;
        }
        const task = await tasks.create(title, (parsed.detail ?? "").trim());
        await handlers.enqueueWake(`task:${task.id}`, taskWakeText(task));
        json(res, 200, { accepted: true, task });
      },
    },
    {
      method: "POST", path: "/task/confirm", auth: true, bodyLimit: 4096,
      handler: async ({ res, body }) => {
        const { id } = body as { id?: string };
        if (!id || !tasks.get(id)) {
          json(res, 404, { error: "task not found" });
          return;
        }
        await tasks.setStatus(id, "done");
        json(res, 200, { ok: true });
      },
    },

    // ---- 提问/回注（M2 延迟决策）----
    {
      method: "GET", path: "/questions", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, { questions: questions.all() });
      },
    },
    {
      method: "POST", path: "/question/answer", auth: true, bodyLimit: MAX_TEXT_BYTES + 4096,
      handler: async ({ res, body }) => {
        const { id, answer } = body as { id?: string; answer?: string };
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
      },
    },

    {
      method: "GET", path: "/feed", auth: true, bodyLimit: null,
      handler: ({ res, url }) => {
        const limit = Math.min(Number(url.searchParams.get("limit")) || 50, 200);
        json(res, 200, { events: feed.recent(limit) });
      },
    },

    // ---- 可观测性（用户知情权：收件表/调用统计/持久化事件历史）----
    // 收件表 = GAH 侧 wake 队列（桌面端 inbox.json 的投递后镜像，字段同源；
    // 投递失败场景侧车往往不在——那时本页也开不了，托盘死信角标兜底）
    // 分页条件查询（管理系统风格）：状态/来源/时间窗/文本包含四维过滤 +
    // page/pageSize 切片；待执行·执行中置顶（第一操作面），其余最新在前。
    {
      method: "GET", path: "/inbox", auth: true, bodyLimit: null,
      handler: ({ res, url }) => {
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
      },
    },
    {
      method: "GET", path: "/obs", auth: true, bodyLimit: null,
      handler: ({ res }) => {
        json(res, 200, obs ? obs.snapshot() : EMPTY_SNAPSHOT);
      },
    },

    {
      method: "GET", path: "/events", auth: true, bodyLimit: null,
      handler: ({ req, res, url }) => {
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
      },
    },
  ];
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
  const routes = buildRoutes(opts);
  const routeIndex = new Map(routes.map((r) => [`${r.method} ${r.path}`, r] as [string, GatewayRoute]));

  const server = http.createServer((req, res) => {
    const url = new URL(req.url ?? "/", "http://127.0.0.1");
    const route = routeIndex.get(`${req.method} ${url.pathname}`);

    // 单 token：Authorization: Bearer 或 ?token=（stdout 捕获 URL 直开用）；
    // 未匹配路径同样先鉴权（旧口径：坏 token 打未知路径回 401 而非 404）
    if (!route || route.auth) {
      const given =
        (req.headers.authorization ?? "").replace(/^Bearer\s+/i, "").trim() ||
        url.searchParams.get("token") ||
        "";
      if (!tokenMatches(given, token)) {
        json(res, 401, { error: "unauthorized" });
        return;
      }
    }
    if (!route) {
      json(res, 404, { error: "not found" });
      return;
    }

    // 通用分发：POST 按注册上限读体＋JSON.parse（坏体→既有 400 形态），
    // handler 抛错/拒绝统一回既有 400 形态；SSE 端点自行写流头与长连接
    //（回放/订阅/心跳/close 清理原样在 handler 内），语义不变
    void (async () => {
      try {
        const body =
          route.bodyLimit == null ? undefined : JSON.parse(await readBody(req, route.bodyLimit));
        await route.handler({ req, res, url, body });
      } catch (err) {
        // handler 已写头后抛错（如 SSE /events 先 writeHead 再订阅）时再
        // writeHead 会 ERR_HTTP_HEADERS_SENT，在本已 void 的 IIFE 里成
        // unhandled rejection 崩侧车——此时只留痕并收口连接，不回 400；
        // 未写头保持既有 400 形态逐字节不变
        if (res.headersSent) {
          console.error(`gah gateway: ${route.method} ${route.path} 写头后抛错：${String(err)}`);
          res.end();
          return;
        }
        json(res, 400, { error: String(err) });
      }
    })().catch((e) => console.error("gah gateway: 分发收口异常", String(e))); // 兜底：catch 内自身异常（如收口失败）留痕，不再外逸成 unhandled rejection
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
    // 优雅关停：先 close（停接入）再立即断开全部既有连接（node≥18.2 API，
    // typeof 特性检测防御）。官方推荐时序——closeAllConnections 紧随 close，
    // 避免网页 /events SSE 长连接令回调（含 SIGINT 关停链的 exit）永不落定
    close: () =>
      new Promise<void>((resolve) => {
        server.close(() => resolve());
        if (typeof server.closeAllConnections === "function") server.closeAllConnections();
      }),
  };
}
