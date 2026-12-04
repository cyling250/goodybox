// ============================================================
// GAH 入口：家目录装配 → 单实例检查 → 网关起服 → 收件箱排空循环。
// stdout 捕获行「gah gateway: <url>?token=…」是 GoodyBox GahModule
// 的对接协议（对齐 DSH「dsh web: …」先例）。
// 家目录：GAH_HOME 环境变量（GoodyBox 注入 %LOCALAPPDATA%/GoodyBox/gah），
// 缺省 ~/.gah（独立开发调试用）。
// ============================================================

import { existsSync, mkdirSync, readdirSync, readFileSync, renameSync, statSync, unlinkSync, writeFileSync } from "node:fs";
import { spawn } from "node:child_process";
import os from "node:os";
import path from "node:path";
import { randomUUID } from "node:crypto";
import { ApprovalGate, withApproval } from "./approval/policy.ts";
import { Compactor } from "./compaction/compaction.ts";
import { loadConfig } from "./config/config.ts";
import { Feed } from "./feed/feed.ts";
import { RunDb } from "./db/db.ts";
import { cronMatches, cronValid } from "./schedule/cron.ts";
import { UserTaskStore } from "./schedule/usertasks.ts";
import { startGateway } from "./gateway/server.ts";
import { AgentLoop, type Tool } from "./loop/loop.ts";
import { McpHub, type McpServerSpec } from "./mcp/client.ts";
import { MCP_MODULES, normalizeToolName } from "./mcp/modules.ts";
import { PROVIDER_PRESETS } from "./provider/presets.ts";
import { ObsLog, scheduleKind } from "./obs/obs.ts";
import { ensureAgentsSeed } from "./prompt/agents-seed.ts";
import { ensureMemorySeed, memoryLineCount } from "./memory/seed.ts";
import { writeOutboxFailure, writeOutboxReply } from "./outbox/reply.ts";
import { QuestionStore } from "./questions/questions.ts";
import { createAskUserTool, createScheduleWakeTool } from "./tools/agent.ts";
import { createGrepTool } from "./tools/grep.ts";
import { createShellTool } from "./tools/shell.ts";
import { TaskStore } from "./tasks/tasks.ts";
import { buildSystemPrompt, DEFAULT_PERSONA } from "./prompt/prompt.ts";
import { DEFAULT_CHAT_IDLE_MINUTES, chatPaths, rotateChatEpisode, shouldRotateChat } from "./session/episodes.ts";
import { OpenAiCompatProvider } from "./provider/provider.ts";
import { WakeInbox, type WakeItem } from "./session/inbox.ts";
import { loadSkills } from "./skills/loader.ts";
import { JsonlSession } from "./session/store.ts";
import { createFsTool } from "./tools/fs.ts";

function pidAlive(pid: number): boolean {
  try {
    process.kill(pid, 0);
    return true;
  } catch {
    return false;
  }
}

async function main(): Promise<void> {
  const home = process.env.GAH_HOME || path.join(os.homedir(), ".gah");
  mkdirSync(home, { recursive: true });

  // 单实例后援：GahModule 看门狗负责清孤儿，pidfile 拦双开（双保险）
  const pidFile = path.join(home, "gah.pid");
  if (existsSync(pidFile)) {
    const prev = Number(readFileSync(pidFile, "utf8").trim());
    if (Number.isFinite(prev) && prev !== process.pid && pidAlive(prev)) {
      console.error(`gah: 已有实例在跑（pid ${prev}），退出`);
      process.exit(1);
    }
  }
  writeFileSync(pidFile, String(process.pid));

  const config = await loadConfig(home);
  // key 三级解析（T-120 起 web 智能体设置页为唯一编辑口）：环境变量
  //（GoodyBox 注入，蓝图 §4）→ config.json provider.apiKey（本机单用户档）→ 空
  const apiKey = process.env[config.provider.apiKeyEnv] || config.provider.apiKey || "";
  if (!apiKey) {
    console.error(
      `gah: 未配置 API Key（环境变量 ${config.provider.apiKeyEnv} / config.json ` +
        `provider.apiKey 均空）——网关照常起服，可在网页「智能体设置」补填`,
    );
  }

  // 脚手架（均仅缺才建，先于提示词装配——首启即有自我定位/指令/看板指引）
  const memorySeeded = ensureMemorySeed(home);
  if (memorySeeded)
    console.log("gah memory: 已播种 memory/MEMORY.md 种子（已有记忆永不触碰）");
  if (ensureAgentsSeed(home))
    console.log("gah agents: 已预置 AGENTS.md（六域清单/双禁令/记忆纪律，用户改写为准）");

  let skills = await loadSkills(config.skillsRoot ?? path.join(home, "skills"));
  const feed = new Feed();
  // 可观测性（用户知情权）：事件持久化+统计，先于一切 publish 订阅——
  // 首启播种等早期事件也入账
  const obs = new ObsLog(path.join(home, "obs"));
  obs.load();
  feed.subscribe((e) => obs.record(e));
  const session = new JsonlSession(path.join(home, "session.jsonl"));
  await session.load();
  // 对话集（视图一）：与自主工作时间线分开（蓝图 §2 原则②），记忆/工具面共用
  let chatSession = new JsonlSession(path.join(home, "chat.jsonl"));
  await chatSession.load();
  // 对话分集（架构核对 A-1，蓝图 §2）：idle 超时分集、归档不经压缩；
  // boot 先补归上一集（跨进程遗留），此后随 30s 节拍与每次对话前巡检
  const chatIdleMinutes = config.chatIdleMinutes ?? DEFAULT_CHAT_IDLE_MINUTES;
  const rotateIfIdle = (): string | null => {
    const { chatPath } = chatPaths(home);
    if (!existsSync(chatPath)) return null;
    if (!shouldRotateChat(statSync(chatPath).mtimeMs, Date.now(), chatIdleMinutes))
      return null;
    const archived = rotateChatEpisode(home);
    if (archived) {
      chatSession = new JsonlSession(chatPath); // 新集从空开始
      feed.publish("chat-archived", undefined, { file: archived });
      console.log(`gah chat: 对话集已归档 ${archived}`);
    }
    return archived;
  };
  rotateIfIdle();
  const inbox = new WakeInbox(path.join(home, "wake.jsonl"));
  await inbox.load();
  const tasks = new TaskStore(path.join(home, "tasks.json"));
  await tasks.load();
  // 用户自定义自动化任务（T-109 批3：CRON 五段，上限 20 条）
  const userTasks = new UserTaskStore(path.join(home, "user-tasks.json"));
  userTasks.load();
  const questions = new QuestionStore(path.join(home, "questions.json"));
  await questions.load();

  const provider = new OpenAiCompatProvider({
    baseURL: config.provider.baseURL,
    apiKey,
    model: config.provider.model,
    presetId: config.provider.id,
    thinking: config.provider.thinking ?? "off",
  });

  // 工具面：内置围栏五件（fs/grep/shell/ask/schedule_wake）+ MCP 域工具
  //（越界能力唯一通道，蓝图 §1），全部过审批闸。T-120 起多 server：
  // 内置按模块（goodybox_mcp_<模块>.exe，9 件）+ 用户自定义（config.mcp
  // .servers），McpHub 统一拉起/对账，网页可热增删启停
  const approvalGate = new ApprovalGate();
  const withGate = (t: Tool): Tool => withApproval(t, approvalGate);
  const builtinNativeTools = [
    createFsTool(home),
    createGrepTool(home),
    createShellTool(home),
    createAskUserTool(questions),
    createScheduleWakeTool(inbox),
  ].map(withGate);
  const builtinToolNames = builtinNativeTools.map((t) => t.spec.name); // 运行时面板（T-114）
  // MCP server 目录四级解析：config.mcp.dir → GAH_MCP_DIR（GoodyBox 注入
  // exe 同目录口径，T-120）→ 旧 GAH_MCP_SERVER 的目录 → 缺省不接入
  const mcpDir =
    config.mcp.dir ||
    process.env.GAH_MCP_DIR ||
    (process.env.GAH_MCP_SERVER ? path.dirname(process.env.GAH_MCP_SERVER) : "");
  const builtinMcpSpecs = (): McpServerSpec[] =>
    MCP_MODULES.map((m) => {
      const command = mcpDir ? path.join(mcpDir, m.exe) : "";
      return {
        key: m.id,
        kind: "builtin" as const,
        title: m.title,
        command,
        enabled: Boolean(mcpDir && existsSync(command)) &&
          (config.mcp.builtin?.[m.id]?.enabled ?? true),
      };
    });
  const userMcpSpecs = (): McpServerSpec[] =>
    Object.entries(config.mcp.servers ?? {}).map(([name, s]) => ({
      key: name,
      kind: "user" as const,
      title: name,
      command: s.command,
      args: s.args,
      env: s.env,
      enabled: s.enabled !== false,
    }));
  const mcpSpecs = (): McpServerSpec[] => [...builtinMcpSpecs(), ...userMcpSpecs()];
  const mcpHub = new McpHub();
  await mcpHub.reconcile(mcpSpecs());
  const snap = mcpHub.snapshot();
  const connectedCount = snap.filter((s) => s.status === "connected").length;
  const failedKeys = snap.filter((s) => s.status === "failed").map((s) => `${s.title}（${s.error ?? ""}）`);
  if (!mcpDir) {
    console.error("gah mcp: 未找到内置模块目录（config.mcp.dir / GAH_MCP_DIR）——仅内置工具可用");
  } else if (failedKeys.length > 0) {
    console.error(`gah mcp: ${connectedCount}/${snap.length} 个 server 已接入；失败：${failedKeys.join("、")}`);
  } else {
    console.log(`gah mcp: ${connectedCount}/${snap.length} 个 server 已接入`);
  }
  // 工具面热更新闭环：MCP 增删启停后重建（T-120；下一轮 run 生效）
  const allTools = () => [...builtinNativeTools, ...mcpHub.allTools().map(withGate)];
  const tools = allTools();

  // web 开关状态（T-115 技能/MCP 页逐项开关）：GAH_HOME/web-state.json，
  // 重启保持；提示词装配与模型工具面读取时过滤。工具名读时经旧→新归一
  //（T-120 拆分改名迁移：旧档开关状态无损落到新名，文件本身不重写）
  const webStatePath = path.join(home, "web-state.json");
  const readWebState = (): { disabledSkills: string[]; disabledTools: string[] } => {
    try {
      const raw = JSON.parse(readFileSync(webStatePath, "utf8")) as {
        disabledSkills?: unknown;
        disabledTools?: unknown;
      };
      return {
        disabledSkills: Array.isArray(raw.disabledSkills) ? (raw.disabledSkills as string[]) : [],
        disabledTools: Array.isArray(raw.disabledTools)
          ? (raw.disabledTools as string[]).map(normalizeToolName)
          : [],
      };
    } catch {
      return { disabledSkills: [], disabledTools: [] };
    }
  };
  const writeWebState = (state: { disabledSkills: string[]; disabledTools: string[] }): boolean => {
    try {
      writeFileSync(webStatePath, JSON.stringify(state, null, 2) + "\n", "utf8");
      return true;
    } catch {
      return false;
    }
  };
  const enabledSkillList = () => {
    const st = readWebState();
    return skills.filter((s) => !st.disabledSkills.includes(s.name));
  };

  const loop = new AgentLoop(provider, tools, {
    maxTurns: config.maxTurns,
    turnTimeoutMs: config.turnTimeoutMs,
    spillDir: path.join(home, "spill"), // 单轮超窗兜底（架构核对 A-2）
    // MCP 页逐项开关（T-115）：禁用工具不进模型工具面，模型点名调用以
    // 文本回告（可自纠改道）；每次 run 现读状态文件——开关即刻生效
    toolEnabled: (name) => !readWebState().disabledTools.includes(name),
    onEvent: (e) => {
      feed.publish(e.type, e.runId, e.data);
      captureRunEvent(e.runId, e.tsMs, e.type, e.data); // 收件条目工作流（/run-events）
    },
  });
  const compactor = new Compactor({ contextTokens: config.provider.contextTokens }, [
    createFsTool(home),
  ]);

  // 串行链：一个智能体一条工作时间线（蓝图 §2 原则②）——自主 run 与对话
  // 轮同锁互斥；工作会话压缩只对自主时间线（对话集整体归档不经压缩）
  let chain: Promise<void> = Promise.resolve();
  let lastSchedule: { kind: string; reply: string; tsMs: number } | null = null;
  // 运行时面板（T-114）：最近一轮真实用量（wake+chat 都更新）与压缩次数
  let lastUsage: {
    runId: string;
    promptTokens: number;
    completionTokens: number;
    tsMs: number;
  } | null = null;
  let compactions = 0;

  // 内置三件套间隔覆盖（跨进程文件协议：GAH 写、GoodyBox AgentInboxModule 读，
  // 对齐 ExternalSyncWatcher dirty 先例）；路径由 GoodyBox 经环境变量注入
  const overridesPath = process.env.GAH_OVERRIDES_FILE ?? "";
  const BUILTIN_DEFAULTS = {
    digestCron: "0 * * * *",
    monthlyCron: "0 4 * * *",
    todoCron: "0 * * * *",
  };
  // 旧数字键兼容（T-116 改口径前的遗留档）：N 小时→"0 */N * * *"、H 点→"0 H * * *"
  const legacyCron = (raw: Record<string, unknown>): Partial<typeof BUILTIN_DEFAULTS> => {
    const out: Partial<typeof BUILTIN_DEFAULTS> = {};
    const n = raw.digestIntervalHours;
    if (typeof n === "number" && n > 0 && n <= 23) out.digestCron = `0 */${n} * * *`;
    const h = raw.monthlyHour;
    if (typeof h === "number" && h >= 0 && h <= 23) out.monthlyCron = `0 ${h} * * *`;
    const t = raw.todoIntervalHours;
    if (typeof t === "number" && t > 0 && t <= 23) out.todoCron = `0 */${t} * * *`;
    return out;
  };
  const readOverrides = (): typeof BUILTIN_DEFAULTS => {
    const base = { ...BUILTIN_DEFAULTS };
    try {
      if (overridesPath && existsSync(overridesPath)) {
        const raw = JSON.parse(readFileSync(overridesPath, "utf8")) as Record<string, unknown>;
        for (const k of Object.keys(base) as Array<keyof typeof base>) {
          if (typeof raw[k] === "string" && cronValid(raw[k])) base[k] = raw[k];
        }
        // 旧键只在缺新键时兜底（迁移兼容，写回时被新键覆盖）
        for (const [k, v] of Object.entries(legacyCron(raw))) {
          if (!(typeof raw[k] === "string" && cronValid(raw[k]))) base[k as keyof typeof base] = v as never;
        }
      }
    } catch {}
    return base;
  };
  const writeOverrides = (patch: Record<string, string>): boolean => {
    if (!overridesPath) return false;
    try {
      mkdirSync(path.dirname(overridesPath), { recursive: true });
      const current = readOverrides();
      for (const k of Object.keys(patch)) {
        const v = patch[k];
        if (typeof v === "string" && cronValid(v)) (current as unknown as Record<string, string>)[k] = v;
      }
      const tmp = overridesPath + ".tmp";
      writeFileSync(tmp, JSON.stringify(current, null, 2), "utf8");
      renameSync(tmp, overridesPath); // 原子替换（dirty 协议同款）
      return true;
    } catch {
      return false;
    }
  };

  // 用户自定义 CRON 任务派发：分钟桶去重，同分钟重复评估不重发
  const minuteBucketOf = (ms: number): string => {
    const d = new Date(ms);
    const pad = (n: number) => String(n).padStart(2, "0");
    return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}-${pad(d.getHours())}-${pad(d.getMinutes())}`;
  };
  const dispatchUserTasks = (): boolean => {
    const now = new Date();
    let fired = false;
    for (const t of userTasks.all()) {
      if (!t.enabled) continue;
      const bucket = minuteBucketOf(now.getTime());
      if (t.lastFireMs && minuteBucketOf(t.lastFireMs) === bucket) continue;
      if (!cronMatches(t.cron, now)) continue;
      userTasks.markFired(t.id, now.getTime());
      inbox.enqueue("schedule", t.prompt, undefined, `user:${t.id}:${bucket}`);
      fired = true;
    }
    return fired;
  };

  // per-run 事件环（收件条目工作流视图，T-109）：runId=收件条目 id 天生一对一；
  // 保留最近 50 个 run × 每件 500 条，超期条目前端显示终态
  const runDb = new RunDb(path.join(home, "gah.db")); // 全量持久化（T-109 批2：本地化数据库）
  // 冷回填：收件表既有条目补进 runs 表（reply 历史不留存记 null）
  for (const i of inbox.all()) {
    if (i.deleted) continue;
    runDb.upsertRun({
      id: i.id, source: i.source, text: i.text, status: i.status,
      createdAtMs: i.createdAtMs, finishedAtMs: i.finishedAtMs ?? null,
      reply: null, error: i.error ?? null,
    });
  }

  const RUN_EVENTS_CAP = 500; // 工作流时间线单条目读取上限（最新 500 条）
  const captureRunEvent = (
    runId: string,
    tsMs: number,
    type: string,
    data?: unknown,
  ): void => {
    runDb.appendEvent({ runId, tsMs, type, data: data === undefined ? null : JSON.stringify(data) });
  };
  const serial = <T>(job: () => Promise<T>): Promise<T> => {
    const p = chain.then(job, job);
    chain = p.then(
      () => undefined,
      () => undefined,
    );
    return p;
  };

  const runWakeItem = async (item: WakeItem): Promise<void> => {
    const taskId = item.source.startsWith("task:") ? item.source.slice(5) : null;
    if (taskId) await tasks.setStatus(taskId, "running", { runId: item.id });
    await inbox.setStatus(item.id, { status: "running", startedAtMs: Date.now() });
    runDb.upsertRun({ id: item.id, source: item.source, text: item.text, status: "running",
      createdAtMs: item.createdAtMs, finishedAtMs: null, reply: null, error: null });
    try {
      // 提示词每轮装配（当前时刻刷新——长驻进程日期不能陈旧，P-108）
      const systemPrompt = await buildSystemPrompt({ home, skills: enabledSkillList(), now: new Date() });
      const outcome = await loop.run(session.messages(), item.text, item.id, undefined, systemPrompt);
      for (const m of outcome.newMessages) await session.appendMessage(m);
      await session.appendMeta({
        event: "run-finished",
        runId: item.id,
        turns: outcome.turns,
        promptTokens: outcome.usage.promptTokens,
      });
      // 压缩判据（蓝图 §2.5）：读真实用量预测越线 → 先落盘后浓缩 →
      // 压缩后基线以 meta 落账（折叠重置）
      if (compactor.shouldCompact(outcome.usage.promptTokens)) {
        feed.publish("compaction-started", item.id, {
          promptTokens: outcome.usage.promptTokens,
        });
        captureRunEvent(item.id, Date.now(), "compaction-started", {
          promptTokens: outcome.usage.promptTokens,
        });
        const result = await compactor.compact(session.messages(), provider);
        await session.appendCompacted(result.messages);
        compactions++;
        feed.publish("compaction-finished", item.id, {
          dropped: result.droppedCount,
          checkpointLength: result.checkpoint.length,
        });
        captureRunEvent(item.id, Date.now(), "compaction-finished", {
          dropped: result.droppedCount,
          checkpointLength: result.checkpoint.length,
        });
        console.log(
          `gah: 压缩完成（浓缩 ${result.droppedCount} 条，checkpoint ${result.checkpoint.length} 字）`,
        );
      }
      await inbox.setStatus(item.id, { status: "done", finishedAtMs: Date.now() });
      runDb.upsertRun({ id: item.id, source: item.source, text: item.text, status: "done",
        createdAtMs: item.createdAtMs, finishedAtMs: Date.now(),
        reply: outcome.reply.slice(0, 4000), error: null });
      if (taskId) {
        await tasks.setStatus(taskId, "review", { result: outcome.reply.slice(0, 2000) });
        feed.publish("task-review", taskId, { reply: outcome.reply.slice(0, 500) });
      }
      // 用户知情权：最近一次定时自动化的结论（/status 看板与 web 状态条）
      if (item.source === "schedule") {
        const kind = scheduleKind(item.text) ?? "记录归纳";
        lastSchedule = { kind, reply: outcome.reply.slice(0, 200), tsMs: Date.now() };
      }
      // 用户知情权闭环：手动派活/回注续办的答复自动写 outbox → 托盘气泡
      //（用户不必守着网页才知道「干的怎么样」；task 源走任务页不双通道打扰）
      if (
        (item.source === "manual" || item.source === "answer") &&
        outcome.reply.trim()
      ) {
        try {
          const name = writeOutboxReply(home, item.id, item.source, outcome.reply);
          feed.publish("outbox-reply", item.id, { file: name });
          captureRunEvent(item.id, Date.now(), "outbox-reply", { file: name });
        } catch (err) {
          console.error(`gah: outbox 回复落盘失败：${String(err)}`);
        }
      }
      lastUsage = {
        runId: item.id,
        promptTokens: outcome.usage.promptTokens,
        completionTokens: outcome.usage.completionTokens,
        tsMs: Date.now(),
      };
      console.log(
        `gah: run ${item.id.slice(0, 8)} 完成（${outcome.turns} 轮，` +
          `${outcome.usage.promptTokens}+${outcome.usage.completionTokens} tok）：` +
          `${outcome.reply.slice(0, 200)}`,
      );
    } catch (err) {
      await inbox.setStatus(item.id, {
        status: "failed",
        error: String(err),
        finishedAtMs: Date.now(),
      });
      await session.appendMeta({ event: "run-failed", runId: item.id, error: String(err) });
      runDb.upsertRun({ id: item.id, source: item.source, text: item.text, status: "failed",
        createdAtMs: item.createdAtMs, finishedAtMs: Date.now(),
        reply: null, error: String(err).slice(0, 2000) });
      if (taskId) {
        await tasks.setStatus(taskId, "failed", { result: String(err).slice(0, 2000) });
        feed.publish("task-failed", taskId, { error: String(err).slice(0, 500) });
      }
      // 三件套失败知情权（成功静默）：一事一文件 → 桌面 AgentOutboxModule
      // 托盘气泡送达；写入失败只记日志，不再波及主链路
      if (item.source === "schedule") {
        try {
          const kind = scheduleKind(item.text) ?? "定时任务";
          writeOutboxFailure(home, kind, item.id, String(err));
        } catch (boxErr) {
          console.error(`gah: outbox 失败落盘异常：${String(boxErr)}`);
        }
      }
      console.error(`gah: run ${item.id.slice(0, 8)} 失败：${String(err)}`);
    }
  };

  const processQueue = async (): Promise<void> => {
    for (;;) {
      const item = inbox.takeNextPending();
      if (!item) break;
      await serial(() => runWakeItem(item));
    }
  };
  inbox.onEnqueued = () => {
    void processQueue();
  };
  // 延迟投递节拍（schedule_wake/A3）：30s 一拍，有到期条目才踢排空
  const dueTimer = setInterval(() => {
    if (dispatchUserTasks()) void processQueue(); // 用户 CRON 到点派发
    if (inbox.hasDue()) void processQueue();
    rotateIfIdle(); // 分集巡检（stat 毫秒级，红线 6）
  }, 30_000);
  dueTimer.unref?.();

  // chat.send（视图一）：同步流式轮，episode 归档在 chat.jsonl
  const runChat = (
    text: string,
    onDelta: (t: string) => void,
  ): Promise<{ reply: string; runId: string }> =>
    serial(async () => {
      rotateIfIdle(); // idle 分集：隔久了的一句话开新集（蓝图 §2 有始有终）
      const runId = randomUUID();
      feed.publish("chat-started", runId, { text: text.slice(0, 200) });
      const systemPrompt = await buildSystemPrompt({ home, skills: enabledSkillList(), now: new Date() });
      runDb.upsertRun({ id: runId, source: "chat", text: text.slice(0, 4000), status: "running",
        createdAtMs: Date.now(), finishedAtMs: null, reply: null, error: null });
      const outcome = await loop.run(chatSession.messages(), text, runId, onDelta, systemPrompt);
      for (const m of outcome.newMessages) await chatSession.appendMessage(m);
      runDb.upsertRun({ id: runId, source: "chat", text: text.slice(0, 4000), status: "done",
        createdAtMs: Date.now(), finishedAtMs: Date.now(), reply: outcome.reply.slice(0, 4000), error: null });
      await chatSession.appendMeta({
        event: "chat-episode",
        runId,
        reply: outcome.reply.slice(0, 2000),
      });
      feed.publish("chat-finished", runId, { reply: outcome.reply.slice(0, 500) });
      lastUsage = {
        runId,
        promptTokens: outcome.usage.promptTokens,
        completionTokens: outcome.usage.completionTokens,
        tsMs: Date.now(),
      };
      return { reply: outcome.reply, runId };
    });

  await processQueue(); // 冷恢复的 pending 立即补跑

  // 状态看板提供方（GET /status）：队列/排定/任务/提问/记忆——用户知情权
  const bootMs = Date.now();
  // ---- 七栏目管理面提供方（T-115）：上下文管理/技能/MCP/个性化提示词
  //——Always-on 不等于隐藏；AGENTS.md 每次现读（32KB 截断同装配口径）。
  const AGENTS_CAP_BYTES = 32 * 1024;
  const readAgentsMd = (): string => {
    try {
      const raw = readFileSync(path.join(home, "AGENTS.md"), "utf8");
      return raw.length > AGENTS_CAP_BYTES ? raw.slice(0, AGENTS_CAP_BYTES) + "\n…[已截断]" : raw;
    } catch {
      return ""; // 无 AGENTS.md = 无个性化指令
    }
  };
  /** 文件名白名单校验（防路径穿越：只允许单段纯名字） */
  const safeName = (name: string): string | null =>
    name && !name.includes("/") && !name.includes("\\") && !name.includes("..") ? name : null;
  const listDirFiles = (dir: string): Array<{ name: string; bytes: number }> => {
    try {
      return readdirSync(dir, { withFileTypes: true })
        .filter((e) => e.isFile())
        .map((e) => ({ name: e.name, bytes: statSync(path.join(dir, e.name)).size }));
    } catch {
      return [];
    }
  };
  const contextList = () => {
    const messages = session.messages().map((m, i) => ({
      index: i,
      role: m.role,
      content: typeof m.content === "string" ? m.content.slice(0, 600) : "",
      toolCalls: (m.tool_calls ?? []).map((c) => c.function.name),
    }));
    return {
      stats: {
        windowTokens: config.provider.contextTokens,
        last: lastUsage,
        sessionMessages: messages.length,
        compactions,
      },
      messages,
      memoryFiles: listDirFiles(path.join(home, "memory")),
      spillFiles: listDirFiles(path.join(home, "spill")),
    };
  };
  const contextDelete = (kind: string, key: string): { deleted: boolean } => {
    if (kind === "message") {
      const index = Number(key);
      const messages = session.messages();
      if (!Number.isInteger(index) || index < 0 || index >= messages.length) return { deleted: false };
      messages.splice(index, 1);
      // 复用压缩基线机制落账（追加式审计；tool 配对由 loop 装配净化兜底）
      void session.appendCompacted(messages);
      return { deleted: true };
    }
    const name = safeName(key);
    if (!name) return { deleted: false };
    const dir = kind === "memory" ? path.join(home, "memory") : kind === "spill" ? path.join(home, "spill") : null;
    if (!dir) return { deleted: false };
    try {
      unlinkSync(path.join(dir, name));
      return { deleted: true };
    } catch {
      return { deleted: false };
    }
  };
  const contextInject = (text: string): { injected: boolean } => {
    const trimmed = text.trim();
    if (!trimmed || Buffer.byteLength(trimmed, "utf8") > 64 * 1024) return { injected: false };
    void session.appendMessage({ role: "user", content: trimmed });
    return { injected: true };
  };
  const skillsRootPath = config.skillsRoot ?? path.join(home, "skills");
  const skillContent = (name: string): { content: string } => {
    const base = safeName(name);
    if (!base) return { content: "" };
    try {
      const raw = readFileSync(path.join(skillsRootPath, base, "SKILL.md"), "utf8");
      return { content: raw.length > 64 * 1024 ? raw.slice(0, 64 * 1024) + "\n…[已截断]" : raw };
    } catch {
      return { content: "" };
    }
  };
  const skillsList = () => {
    const st = readWebState();
    return {
      skillsRoot: skillsRootPath,
      skills: skills.map((s) => ({
        name: s.name,
        description: s.description,
        hint: s.hint,
        enabled: !st.disabledSkills.includes(s.name),
      })),
    };
  };
  const setSkillEnabled = (name: string, enabled: boolean): boolean => {
    if (!skills.some((s) => s.name === name)) return false;
    const st = readWebState();
    const next = st.disabledSkills.filter((n) => n !== name);
    if (!enabled) next.push(name);
    return writeWebState({ ...st, disabledSkills: next });
  };
  // ---- MCP 管理面（T-120 重做：内置模块卡片 + 用户自定义 server CRUD）----
  const mcpList = () => {
    const st = readWebState();
    const decorate = (entry: ReturnType<McpHub["snapshot"]>[number]) => ({
      key: entry.key,
      kind: entry.kind,
      title: entry.title,
      command: entry.command,
      enabled: entry.enabled,
      status: entry.status,
      error: entry.error,
      tools: entry.tools.map((t) => {
        const name = normalizeToolName(t.name);
        return { name, description: t.description, enabled: !st.disabledTools.includes(name) };
      }),
    });
    const snap = mcpHub.snapshot();
    return {
      modules: snap.filter((s) => s.kind === "builtin").map(decorate),
      servers: snap.filter((s) => s.kind === "user").map(decorate),
      builtinTools: builtinToolNames,
    };
  };
  const knownMcpToolNames = (): string[] =>
    mcpHub.snapshot().flatMap((s) => s.tools.map((t) => normalizeToolName(t.name)));
  const setToolEnabled = (name: string, enabled: boolean): boolean => {
    const key = normalizeToolName(name);
    if (!knownMcpToolNames().includes(key)) return false;
    const st = readWebState();
    const next = st.disabledTools.filter((n) => n !== key);
    if (!enabled) next.push(key);
    return writeWebState({ ...st, disabledTools: next });
  };
  /** MCP 形态变更后统一收口：对账 hub → 重建工具面（热生效，免侧车重启） */
  const applyMcpSpecs = async (): Promise<boolean> => {
    try {
      await mcpHub.reconcile(mcpSpecs());
      loop.setTools(allTools());
      return true;
    } catch {
      return false;
    }
  };
  const upsertUserServer = (
    name: string,
    data: { command?: unknown; args?: unknown; env?: unknown; enabled?: unknown },
  ): { ok: boolean; error?: string } => {
    const key = (name ?? "").trim();
    const command = typeof data.command === "string" ? data.command.trim() : "";
    if (!key || /[\\/:*?"<>|]/.test(key)) return { ok: false, error: "名称必填且不得含路径分隔符" };
    if (!command) return { ok: false, error: "command 必填（stdio 启动命令）" };
    const args = Array.isArray(data.args) ? (data.args as unknown[]).filter((a): a is string => typeof a === "string") : undefined;
    let env: Record<string, string> | undefined;
    if (data.env && typeof data.env === "object") {
      env = {};
      for (const [k, v] of Object.entries(data.env as Record<string, unknown>)) {
        if (typeof k === "string" && k && typeof v === "string") env[k] = v;
      }
      if (Object.keys(env).length === 0) env = undefined;
    }
    const servers = { ...(config.mcp.servers ?? {}) };
    servers[key] = {
      command,
      ...(args && args.length > 0 ? { args } : {}),
      ...(env ? { env } : {}),
      enabled: data.enabled !== false,
    };
    config.mcp.servers = servers;
    return { ok: true };
  };
  const deleteUserServer = (name: string): { ok: boolean } => {
    const servers = { ...(config.mcp.servers ?? {}) };
    if (!servers[name]) return { ok: false };
    delete servers[name];
    config.mcp.servers = servers;
    return { ok: true };
  };
  // config.json 持久化（provider/mcp 两节共用；tmp+rename 原子替换，对齐
  // builtin-overrides 写盘先例）
  const persistConfig = (): boolean => {
    try {
      const cfgPath = path.join(home, "config.json");
      let raw: Record<string, unknown> = {};
      try {
        raw = JSON.parse(readFileSync(cfgPath, "utf8")) as Record<string, unknown>;
      } catch {
        // 无 config.json = 从空开始写
      }
      const next = { ...raw, provider: { ...(config.provider as unknown as Record<string, unknown>) }, mcp: { ...(config.mcp as unknown as Record<string, unknown>) } };
      const tmp = cfgPath + ".tmp";
      writeFileSync(tmp, JSON.stringify(next, null, 2) + "\n", "utf8");
      renameSync(tmp, cfgPath);
      return true;
    } catch {
      return false;
    }
  };
  // 模型 API（T-120 智能体设置页唯一编辑口）：读现值 + 热更新 + 持久化
  const providerGet = () => ({
    id: config.provider.id,
    baseURL: provider.getConfig().baseURL,
    apiKey: provider.getConfig().apiKey,
    apiKeyEnv: config.provider.apiKeyEnv,
    model: provider.getConfig().model,
    thinking: provider.getThinking(),
    contextTokens: config.provider.contextTokens,
    presets: Object.values(PROVIDER_PRESETS).map((p) => ({
      id: p.id, label: p.label, baseURL: p.baseURL, model: p.model,
    })),
  });
  const providerSet = (
    patch: Record<string, unknown>,
  ): { ok: boolean; error?: string } => {
    const id = typeof patch.id === "string" && (PROVIDER_PRESETS[patch.id] || patch.id === "custom") ? patch.id : null;
    if (!id) return { ok: false, error: "预设 id 非法（deepseek/glm/openai/custom）" };
    const baseURL = typeof patch.baseURL === "string" ? patch.baseURL.trim() : "";
    if (!/^https?:\/\/.+/.test(baseURL)) return { ok: false, error: "Base URL 需为 http(s) 地址" };
    const model = typeof patch.model === "string" ? patch.model.trim() : "";
    if (!model) return { ok: false, error: "模型名必填" };
    if (typeof patch.apiKey !== "string") return { ok: false, error: "apiKey 必填（可为空串）" };
    const contextTokens = Number(patch.contextTokens);
    if (!Number.isFinite(contextTokens) || contextTokens < 4096 || contextTokens > 10_000_000)
      return { ok: false, error: "上下文上限需为 4096~10000000 的数值" };
    const thinking = typeof patch.thinking === "string" && ["off", "low", "medium", "high"].includes(patch.thinking)
      ? (patch.thinking as "off" | "low" | "medium" | "high")
      : provider.getThinking();
    const apiKeyEnv = id === "custom" ? config.provider.apiKeyEnv : PROVIDER_PRESETS[id].apiKeyEnv;
    // 热应用（进程内重建，下一轮生效，免侧车重启）
    provider.updateConfig({ baseURL, apiKey: patch.apiKey, model, presetId: id });
    provider.setThinking(thinking);
    config.provider.id = id;
    config.provider.baseURL = baseURL;
    config.provider.model = model;
    config.provider.apiKey = patch.apiKey;
    config.provider.apiKeyEnv = apiKeyEnv;
    config.provider.contextTokens = contextTokens;
    config.provider.thinking = thinking;
    compactor.setContextTokens(contextTokens);
    const persisted = persistConfig();
    return persisted ? { ok: true } : { ok: true, error: "已热生效，但 config.json 写盘失败（重启后回旧值）" };
  };
  // 测试连接：用表单现值起一次性 provider 发真实最小请求（20s 上限）
  const providerTest = async (
    patch: Record<string, unknown>,
  ): Promise<{ ok: boolean; reply?: string; error?: string }> => {
    const cur = provider.getConfig();
    const baseURL = typeof patch.baseURL === "string" && patch.baseURL.trim() ? patch.baseURL.trim() : cur.baseURL;
    const apiKey = typeof patch.apiKey === "string" ? patch.apiKey : cur.apiKey;
    const model = typeof patch.model === "string" && patch.model.trim() ? patch.model.trim() : cur.model;
    const id = typeof patch.id === "string" && (PROVIDER_PRESETS[patch.id] || patch.id === "custom") ? patch.id : cur.presetId || config.provider.id;
    if (!/^https?:\/\/.+/.test(baseURL)) return { ok: false, error: "Base URL 非法" };
    if (!apiKey.trim()) return { ok: false, error: "API Key 为空" };
    if (!model) return { ok: false, error: "模型名为空" };
    const tester = new OpenAiCompatProvider({ baseURL, apiKey, model, presetId: id, maxRetries: 0 });
    try {
      const out = await tester.turn(
        [{ role: "user", content: "连接测试：只回复两个字「正常」" }],
        [],
        undefined,
        AbortSignal.timeout(20_000),
      );
      const text = typeof out.message.content === "string" ? out.message.content : "";
      return { ok: true, reply: text.trim().slice(0, 80) || "（空回复，端点可达）" };
    } catch (err) {
      return { ok: false, error: String(err).slice(0, 300) };
    }
  };
  // 内置模块启停（热生效）
  const mcpModuleSet = async (id: string, enabled: boolean): Promise<{ ok: boolean }> => {
    if (!MCP_MODULES.some((m) => m.id === id)) return { ok: false };
    const builtin = { ...(config.mcp.builtin ?? {}) };
    if (enabled) delete builtin[id]; // 缺省键 = 启用（配置面保持最小）
    else builtin[id] = { enabled: false };
    config.mcp.builtin = builtin;
    if (!persistConfig()) return { ok: false };
    return { ok: await applyMcpSpecs() };
  };
  // 用户自定义 server 增改（热生效；name 为键）
  const mcpServerUpsert = async (
    name: string,
    data: Record<string, unknown>,
  ): Promise<{ ok: boolean; error?: string }> => {
    const res = upsertUserServer(name, data);
    if (!res.ok) return res;
    if (!persistConfig()) return { ok: false, error: "config.json 写盘失败" };
    const applied = await applyMcpSpecs();
    return applied ? { ok: true } : { ok: false, error: "server 启动失败（配置已保存）" };
  };
  const mcpServerDelete = async (name: string): Promise<{ ok: boolean }> => {
    if (!deleteUserServer(name).ok) return { ok: false };
    if (!persistConfig()) return { ok: false };
    return { ok: await applyMcpSpecs() };
  };
  // 打开文件夹（T-116 技能页 / T-120 用户自定义 MCP）：explorer 起独立进程
  const openDir = (kind: string, name?: string): { ok: boolean } => {
    let dir: string | null = null;
    if (kind === "skills") dir = skillsRootPath;
    else if (kind === "home") dir = home;
    else if (kind === "mcp-user") {
      const server = name ? config.mcp.servers?.[name] : undefined;
      if (!server) return { ok: false };
      // 命令带路径分隔符 → 其所在目录；裸命令名（PATH 上）→ GAH 家目录
      if (server.command.includes("/") || server.command.includes("\\")) {
        dir = path.dirname(server.command);
      } else {
        dir = home;
      }
    }
    if (!dir || !existsSync(dir)) return { ok: false };
    try {
      const child = spawn("explorer.exe", [dir], { detached: true, stdio: "ignore" });
      child.unref();
      return { ok: true };
    } catch {
      return { ok: false };
    }
  };
  // 模型思考强度快捷口（T-116 语义保留）：provider 热切换 + 持久化
  //（T-120 起落 persistConfig 统一写盘；完整模型 API 编辑走 /provider）
  const modelConfigSet = (thinking: string): { ok: boolean } => {
    const levels = ["off", "low", "medium", "high"];
    if (!levels.includes(thinking)) return { ok: false };
    provider.setThinking(thinking as "off" | "low" | "medium" | "high");
    config.provider.thinking = thinking as "off" | "low" | "medium" | "high";
    return { ok: persistConfig() };
  };
  const gateway = await startGateway({
    port: config.gatewayPort,
    feed,
    inbox,
    tasks,
    questions,
    obs,
    handlers: {
      chat: runChat,
      enqueueWake: (source, text, dedupKey) => inbox.enqueue(source, text, undefined, dedupKey),
      // 工作流时间线读 gah.db（T-114：旧内存环重启即清零，用户报「看不到
      // 对话过程」根因；DB 全量持久化——含每轮 assistant-message 全文）
      runEvents: (runId) => {
        const rows = runDb.queryEvents(runId);
        const recent = rows.length > RUN_EVENTS_CAP ? rows.slice(-RUN_EVENTS_CAP) : rows;
        return recent.map((r) => ({
          tsMs: r.tsMs,
          type: r.type,
          data: r.data == null ? undefined : (JSON.parse(r.data) as unknown),
        }));
      },
      contextList,
      contextDelete,
      contextInject,
      skillsList: () => skillsList(),
      skillsRefresh: async () => {
        skills = await loadSkills(skillsRootPath);
        return skillsList();
      },
      skillContent,
      toggleSkill: (name, enabled) => ({ ok: setSkillEnabled(name, enabled) }),
      mcpList,
      toggleTool: (name, enabled) => ({ ok: setToolEnabled(name, enabled) }),
      mcpModuleSet,
      mcpServerUpsert,
      mcpServerDelete,
      providerGet,
      providerSet,
      providerTest,
      modelConfigGet: () => ({
        thinking: provider.getThinking(),
        model: config.provider.model,
        preset: config.provider.id,
      }),
      modelConfigSet,
      openDir,
      promptGet: () => ({ persona: DEFAULT_PERSONA, content: readAgentsMd() }),
      promptSave: (text) => {
        const bytes = Buffer.byteLength(text, "utf8");
        if (!text.trim() || bytes > AGENTS_CAP_BYTES) return { saved: false, bytes: 0 };
        try {
          writeFileSync(path.join(home, "AGENTS.md"), text, "utf8");
          return { saved: true, bytes };
        } catch {
          return { saved: false, bytes: 0 };
        }
      },
      deleteWakes: (ids) => inbox.deleteIds(ids),
      scheduleGet: () => ({
        builtin: readOverrides(),
        custom: userTasks.all() as unknown[],
      }),
      builtinSet: (patch: Record<string, string>) => {
        const written = writeOverrides(patch);
        return { written, builtin: readOverrides() };
      },
      customAdd: (name, cron, prompt) => userTasks.add(name, cron, prompt),
      customUpdate: (id, patch) => userTasks.update(id, patch),
      customDelete: (id) => userTasks.remove(id),
      queryRuns: (f) => runDb.queryRuns(f),
      select: (sql) => runDb.selectReadOnly(sql),
      status: () => {
        const now = Date.now();
        const delayed = [...inbox.all()].filter(
          (i) =>
            !i.deleted &&
            i.status === "pending" &&
            i.deliverAtMs &&
            i.deliverAtMs > now,
        );
        const byStatus = { accepted: 0, running: 0, review: 0, done: 0, failed: 0 };
        for (const t of tasks.all()) byStatus[t.status] = (byStatus[t.status] ?? 0) + 1;
        const nextWake = delayed
          .map((i) => i.deliverAtMs!)
          .reduce<number | null>((min, m) => (min === null || m < min ? m : min), null);
        return {
          pending: inbox.pendingCount(),
          scheduled: delayed.length,
          nextWakeAtMs: nextWake ?? null,
          tasks: byStatus,
          questionsPending: questions.pending().length,
          lastSchedule,
          memoryLines: memoryLineCount(home),
          model: config.provider.model,
          uptimeMs: now - bootMs,
        };
      },
    },
  });
  console.log(`gah gateway: ${gateway.url}`);
  console.log(`gah home: ${home}`);

  const shutdown = (): void => {
    try {
      unlinkSync(pidFile);
    } catch {
      // 已被并发收口
    }
    runDb.close();
    void mcpHub.stop().catch(() => {});
    void gateway.close().finally(() => process.exit(0));
  };
  process.on("SIGINT", shutdown);
  process.on("SIGTERM", shutdown);
}

function drainPromise_PENDING(): boolean {
  return false;
}

main().catch((err) => {
  console.error("gah fatal:", err);
  process.exit(1);
});
