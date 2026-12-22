// ============================================================
// GAH 入口：家目录装配 → 单实例检查 → 网关起服 → 收件箱排空循环。
// stdout 捕获行「gah gateway: <url>?token=…」是 GoodyBox GahModule
// 的对接协议（对齐 DSH「dsh web: …」先例）。
// 家目录：GAH_HOME 环境变量（GoodyBox 注入 %LOCALAPPDATA%/GoodyBox/gah），
// 缺省 ~/.gah（独立开发调试用）。
// 批 6：管理面按域拆到 src/admin/*（webstate/overrides/contextAdmin/
// mcpAdmin/providerAdmin），本文件只留装配接线——admin 互不引用，
// 共享状态（session/config/provider/hub 等）由本层单向注入。
// ============================================================

import { existsSync, mkdirSync, readFileSync, renameSync, statSync, unlinkSync, writeFileSync } from "node:fs";
import os from "node:os";
import path from "node:path";
import { randomUUID } from "node:crypto";
import { ApprovalGate, withApproval } from "./approval/policy.ts";
import { Compactor } from "./compaction/compaction.ts";
import { loadConfig } from "./config/config.ts";
import { Feed } from "./feed/feed.ts";
import { EVENT_DATA_CAP, EVENT_RETENTION_MS, RunDb, toTimelineEvents } from "./db/db.ts";
import { cronMatches } from "./schedule/cron.ts";
import { UserTaskStore } from "./schedule/usertasks.ts";
import { startGateway } from "./gateway/server.ts";
import { AgentLoop, type Tool } from "./loop/loop.ts";
import { McpHub, type McpServerSpec } from "./mcp/client.ts";
import { ObsLog, scheduleKind } from "./obs/obs.ts";
import { ensureAgentsSeed } from "./prompt/agents-seed.ts";
import { ensureMemorySeed, memoryLineCount } from "./memory/seed.ts";
import {
  archiveMemoryNote,
  clipToWorkspace,
  ensurePersonalWorkspace,
  importDroppedFileToWorkspace,
  inspectPersonalBacklog,
  listMemorySnapshots,
  listWorkspaceFiles,
  moveWorkspaceNote,
  pinMemoryRule,
  readMemoryNote,
  readWorkspaceNote,
  rollbackMemorySnapshot,
  saveMemoryNote,
  saveWorkspaceNote,
  searchPersonalKnowledge,
} from "./memory/workspace.ts";
import {
  ensureAlwaysOnConfig,
  handleAlwaysOnEvent,
  readAlwaysOnConfig,
  readAlwaysOnState,
  updateAlwaysOnConfig,
  type AlwaysOnConfig,
  type AlwaysOnEventType,
} from "./alwayson/alwayson.ts";
import { HookRegistry } from "./hooks/hooks.ts";
import {
  detectWhisperEngine,
  listMeetingRecordings,
  readRecorderState,
  sendRecorderCommand,
  transcribeMeetingWavOffline,
  triggerMeetingSummary,
} from "./meeting/meeting.ts";
import { writeOutboxFailure, writeOutboxNotice, writeOutboxReply } from "./outbox/reply.ts";
import { QuestionStore } from "./questions/questions.ts";
import { createAskUserTool, createScheduleWakeTool } from "./tools/agent.ts";
import { createGrepTool } from "./tools/grep.ts";
import { createShellTool } from "./tools/shell.ts";
import { TaskStore } from "./tasks/tasks.ts";
import { buildSystemPrompt, withClock } from "./prompt/prompt.ts";
import { DEFAULT_CHAT_IDLE_MINUTES, chatPaths, rotateChatEpisode, shouldRotateChat } from "./session/episodes.ts";
import { OpenAiCompatProvider } from "./provider/provider.ts";
import { WakeInbox, isStateless, type WakeItem } from "./session/inbox.ts";
import { loadSkills } from "./skills/loader.ts";
import { AppendLog, JsonlSession } from "./session/store.ts";
import { createDrainer } from "./session/drainer.ts";
import { createFsTool } from "./tools/fs.ts";
import { createWebStateStore } from "./admin/webstate.ts";
import { createOverrides } from "./admin/overrides.ts";
import { createContextAdmin } from "./admin/contextAdmin.ts";
import { createMcpAdmin } from "./admin/mcpAdmin.ts";
import { createProviderAdmin } from "./admin/providerAdmin.ts";
import { DEFAULT_PRICES, estimateCostCny, type PriceTable } from "./usage/cost.ts";
import { createBudgetGuard } from "./usage/budget.ts";
import {
  DEFAULT_DREAM_CONFIG,
  latestReportFile,
  readReportFile,
  runDreamCycle,
} from "./dream/dream.ts";
import { dreamBacklogChars } from "./dream/collect.ts";
import { readDreamState, sameLocalDay, writeDreamState } from "./dream/state.ts";
import { capValue } from "./util/cap.ts";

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
  // key 三级解析（T-120 起 web 智能体设置页为唯一编辑口，config.json 唯一真源）：
  // config.json provider.apiKey（本机单用户档）→ 环境变量兜底（GoodyBox 注入，
  // 蓝图 §4）→ 空。config.json 必须先于环境变量：网页改 key 落盘后侧车重启，
  // 不得被 GahModule 按 ini 注入的旧环境变量盖回（T-127 批 5f 口径）
  const apiKey = config.provider.apiKey || process.env[config.provider.apiKeyEnv] || "";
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
  ensurePersonalWorkspace(home);
  ensureAlwaysOnConfig(home);
  if (ensureAgentsSeed(home))
    console.log("gah agents: 已预置 AGENTS.md（六域清单/双禁令/记忆纪律，用户改写为准）");

  const skills = await loadSkills(config.skillsRoot ?? path.join(home, "skills"));
  const feed = new Feed();
  // 可观测性（用户知情权）：事件持久化+统计，先于一切 publish 订阅——
  // 首启播种等早期事件也入账
  const obs = new ObsLog(path.join(home, "obs"));
  obs.load();
  feed.subscribe((e) => obs.record(e));
  const session = new JsonlSession(path.join(home, "session.jsonl"));
  await session.load();
  // 无历史 run 转录流水（T-127 批 1-2）：定时任务按日分文件写 autolog/，
  // 主时间线只留对话与手动派活（蓝图原则①④——定时任务不背历史、不污染
  // 主时间线；autolog 只增不回读，30 天前旧档构造时自清）
  const autolog = new AppendLog(path.join(home, "autolog"));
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
  //（越界能力唯一通道，蓝图 §1），全部过审批闸。goodybox-cli 切换后 MCP 面
  // 只剩用户自定义 server（config.mcp.servers）——内置九模块 goodybox_mcp_*
  // .exe 删除，域能力改由桌面注入的 goodybox-cli.exe 经 shell 工具直调（环境
  // 变量随 shell 子进程透传）；旧档 mcp.builtin 键加载即丢弃（config.ts）
  const approvalGate = new ApprovalGate();
  const withGate = (t: Tool): Tool => withApproval(t, approvalGate);
  // per-run 模式标记（批 1-2）：runWakeItem 开跑置位、finally 复位——须在
  // 工具装配之前声明，schedule_wake 经闭包继承「排定它的那次 run」的模式
  const runCtx: { stateless: boolean } = { stateless: false };
  // T-140 用户裁决：GoodyBox 数据目录（GAH 家上级——日历任务/收纳盒/记忆
  // 等软件数据文件）纳入 fs/grep 围栏授权根，agent 可直接读写；软件运行
  // 文件（安装目录）与数据目录之外的外部操作仍先向用户请示
  const dataRootForFence = path.dirname(home);
  const builtinNativeTools = [
    createFsTool(home, { extraRoots: [dataRootForFence] }),
    createGrepTool(home, { extraRoots: [dataRootForFence] }),
    createShellTool(home),
    createAskUserTool(questions),
    createScheduleWakeTool(inbox, { stateless: () => runCtx.stateless }),
  ].map(withGate);
  const builtinToolNames = builtinNativeTools.map((t) => t.spec.name); // 运行时面板（T-114）
  const mcpSpecs = (): McpServerSpec[] =>
    Object.entries(config.mcp.servers ?? {}).map(([name, s]) => ({
      key: name,
      kind: "user" as const,
      title: name,
      command: s.command,
      args: s.args,
      env: s.env,
      enabled: s.enabled !== false,
    }));
  const mcpHub = new McpHub();
  await mcpHub.reconcile(mcpSpecs());
  const snap = mcpHub.snapshot();
  const connectedCount = snap.filter((s) => s.status === "connected").length;
  const failedKeys = snap.filter((s) => s.status === "failed").map((s) => `${s.title}（${s.error ?? ""}）`);
  // 零 server = 正常态（内置删除后常见形态），静默不打日志
  if (failedKeys.length > 0) {
    console.error(`gah mcp: ${connectedCount}/${snap.length} 个 server 已接入；失败：${failedKeys.join("、")}`);
  } else if (snap.length > 0) {
    console.log(`gah mcp: ${connectedCount}/${snap.length} 个 server 已接入`);
  }
  // 工具面热更新闭环：MCP 增删启停后重建（T-120；下一轮 run 生效）
  const allTools = () => [...builtinNativeTools, ...mcpHub.allTools().map(withGate)];
  const tools = allTools();

  // web 开关状态存取（批 6 拆到 admin/webstate.ts，500ms 读缓存随域内聚）：
  // GAH_HOME/web-state.json，重启保持；提示词装配与模型工具面读取时过滤
  const webStatePath = path.join(home, "web-state.json");
  const webState = createWebStateStore(webStatePath);
  const hooks = new HookRegistry(home);
  await hooks.reload();

  const loop = new AgentLoop(provider, tools, {
    maxTurns: config.maxTurns,
    turnTimeoutMs: config.turnTimeoutMs,
    spillDir: path.join(home, "spill"), // 单轮超窗兜底（架构核对 A-2）
    // MCP 页逐项开关（T-115）：禁用工具不进模型工具面，模型点名调用以
    // 文本回告（可自纠改道）；每次 run 现读状态文件——开关即刻生效
    toolEnabled: (name) => !webState.read().disabledTools.includes(name),
    beforeTool: (ctx) => hooks.runBeforeTool(ctx),
    onEvent: (e) => {
      feed.publish(e.type, e.runId, e.data);
      captureRunEvent(e.runId, e.tsMs, e.type, e.data); // 收件条目工作流（/run-events）
    },
  });
  const compactor = new Compactor(
    // 轮超时口径与 loop 对齐（config.turnTimeoutMs）：压缩轮的 provider 调用
    // 也限时，防卡流挂死串行链（工单批3-7）
    { contextTokens: config.provider.contextTokens, turnTimeoutMs: config.turnTimeoutMs },
    [createFsTool(home)],
  );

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

  // ---- 七栏目管理面提供方（T-115）按域拆分（批 6）：上下文/技能/个性化
  // 提示词 → contextAdmin；MCP → mcpAdmin；模型 API → providerAdmin；
  // web 开关 → webstate；内置三件套间隔 → overrides。admin 模块互不引用，
  // 依赖经本装配层显式注入（依赖方向单向：admin ← main）。
  const skillsRootPath = config.skillsRoot ?? path.join(home, "skills");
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
  const contextAdmin = createContextAdmin({
    home,
    session,
    skillsRoot: skillsRootPath,
    initialSkills: skills,
    windowTokens: () => config.provider.contextTokens,
    runtimeStats: () => ({ last: lastUsage, compactions }),
    webState,
  });
  const mcpAdmin = createMcpAdmin({
    mcpHub,
    config,
    builtinToolNames,
    webState,
    getSpecs: () => mcpSpecs(),
    rebuildTools: () => loop.setTools(allTools()),
    home,
    skillsRoot: skillsRootPath,
    persistConfig,
  });
  const providerAdmin = createProviderAdmin({
    provider,
    config,
    persistConfig,
    setContextTokens: (n) => compactor.setContextTokens(n),
    onTestUsage: (usage) => recordUsage("test", "test", usage),
  });

  // 内置三件套间隔覆盖（批 6 拆到 admin/overrides.ts；跨进程文件协议：
  // GAH 写、GoodyBox AgentInboxModule 读）；路径由 GoodyBox 经环境变量注入
  const overrides = createOverrides(process.env.GAH_OVERRIDES_FILE ?? "");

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
  // 冷回填：收件表既有条目补进 runs 表——仅缺才插（insertIfAbsent）。
  // 不用 upsertRun：既有 live 行总是比收件表快照新（reply 只在完成时落账、
  // done/failed 终态不可逆），整行让位同时保住 reply 历史与终态不被回填改回
  //（此前 upsert 覆写 reply=null，重启即丢运行史答复）；live 更新路径
  // （running→done/failed 的完整覆写）不受影响，语义见 RunDb.insertIfAbsent 注释
  for (const i of inbox.all()) {
    if (i.deleted) continue;
    runDb.insertIfAbsent({
      id: i.id, source: i.source, text: i.text, status: i.status,
      createdAtMs: i.createdAtMs, finishedAtMs: i.finishedAtMs ?? null,
      reply: null, error: i.error ?? null,
    });
  }

  const RUN_EVENTS_CAP = 500; // 工作流时间线单条目读取上限（最新 500 条）
  // events 保留期（30 天）：启动即清一次，此后挂进既有 30s 节拍——按「上次
  // 清理日」去重（进程内存标记即可），每天至多真删一次，节拍内零开销
  let lastPruneDay = "";
  const pruneEventsRetained = (): void => {
    const day = new Date().toISOString().slice(0, 10);
    if (day === lastPruneDay) return;
    lastPruneDay = day;
    try {
      const removed = runDb.pruneEvents(Date.now() - EVENT_RETENTION_MS);
      if (removed > 0) console.log(`gah db: events 保留期清理 ${removed} 条（超 30 天）`);
    } catch (err) {
      console.error(`gah db: events 保留期清理失败：${String(err)}`);
    }
  };
  pruneEventsRetained();
  const captureRunEvent = (
    runId: string,
    tsMs: number,
    type: string,
    data?: unknown,
  ): void => {
    // 对象级截断先于 stringify（R5-09）：原先由 DB 层对 stringify 产物做
    // 字符串切片，必产非法 JSON、动态页 /run-events 整 run 400；capValue 口径
    // 同 obs 落盘（提取到 util/cap.ts 共享），上限持 EVENT_DATA_CAP
    runDb.appendEvent({
      runId,
      tsMs,
      type,
      data: data === undefined ? null : JSON.stringify(capValue(data, EVENT_DATA_CAP)),
    });
  };
  const serial = <T>(job: () => Promise<T>): Promise<T> => {
    const p = chain.then(job, job);
    chain = p.then(
      () => undefined,
      () => undefined,
    );
    return p;
  };

  // ---- 全量记账 + 日预算熔断（T-127 批 3，蓝图原则⑤「每次调用都记账」）----
  // kind 取值：run（有历史 wake）/ run-auto（无历史定时）/ chat / compact-save /
  // compact-summary / test / dream-plan / dream-apply（批 4 接入）
  const pricing: PriceTable = { ...DEFAULT_PRICES, ...(config.pricing ?? {}) };
  const dailyCny = config.budget?.dailyCny ?? 2;
  const budgetGuard = createBudgetGuard({ dailyCny });
  const recordUsage = (
    kind: string,
    runId: string,
    usage: { promptTokens?: number; completionTokens?: number; cacheHitTokens?: number },
  ): void => {
    try {
      runDb.appendUsage({
        tsMs: Date.now(),
        runId,
        kind,
        model: config.provider.model,
        promptTokens: usage.promptTokens ?? 0,
        completionTokens: usage.completionTokens ?? 0,
        cacheHitTokens: usage.cacheHitTokens ?? 0,
      });
    } catch (err) {
      console.error(`gah db: usage_log 写入失败：${String(err)}`); // 记账失败不波及主链路
    }
  };
  // 今日估算（本地日）：逐行按调用时刻分高峰/闲时估价后求和（预算闸输入）
  const todayUsedCny = (): number => {
    const dayStart = new Date();
    dayStart.setHours(0, 0, 0, 0);
    return runDb
      .usageRows(dayStart.getTime(), Date.now())
      .reduce((sum, r) => sum + estimateCostCny(r, r.tsMs, pricing), 0);
  };
  // 账户闸上锁托盘通知（每道闸每天至多一条由 guard 判定；写 outbox 一事一文件）
  const notifyAccountLocked = (runId: string, errText: string): void => {
    try {
      const name = writeOutboxNotice(
        home,
        "账户暂停",
        runId,
        "模型 API 返回 401/402/403（key 无效或余额耗尽），定时类自动化已暂停；" +
          "充值或修正 key 后，下一次任意成功调用会自动恢复。\n\n最新错误：\n" +
          errText.slice(0, 500),
      );
      feed.publish("outbox-reply", runId, { file: name });
    } catch (noticeErr) {
      console.error(`gah: 账户暂停通知落盘失败：${String(noticeErr)}`);
    }
  };
  // 预算闸熔断托盘通知
  const notifyBudgetExhausted = (runId: string): void => {
    try {
      const name = writeOutboxNotice(
        home,
        "预算熔断",
        runId,
        `今日模型估算花费已达日预算 ¥${dailyCny.toFixed(2)}，定时类自动化暂停至明日 ` +
          "（对话与手动派活不受影响）。可在网页「智能体设置」调高预算或置 0 关闭熔断。",
      );
      feed.publish("outbox-reply", runId, { file: name });
    } catch (noticeErr) {
      console.error(`gah: 预算熔断通知落盘失败：${String(noticeErr)}`);
    }
  };

  const runWakeItem = async (item: WakeItem): Promise<void> => {
    const taskId = item.source.startsWith("task:") ? item.source.slice(5) : null;
    if (taskId) await tasks.setStatus(taskId, "running", { runId: item.id });
    // running 已由 takeNextPending 取即认领置位（批 1-1），此处不再重复置
    runDb.upsertRun({ id: item.id, source: item.source, text: item.text, status: "running",
      createdAtMs: item.createdAtMs, finishedAtMs: null, reply: null, error: null });
    // 无历史判定（批 1-2）：定时任务 base 取空、转录写 autolog——不背主
    // 时间线（R2 滚雪球根修）、也不污染主时间线；压缩只属于主时间线
    const stateless = isStateless(item);
    runCtx.stateless = stateless;
    const log: Pick<JsonlSession, "appendMessage" | "appendMeta"> = stateless ? autolog : session;
    const base = stateless ? [] : session.messages();
    try {
      // 日预算熔断（批 3）：只拦无历史定时类 run——两道闸（今日估算 ≥ 日预算 /
      // 账户 401/402/403 上锁），拦下即收口 failed 并按需发托盘通知
      if (stateless) {
        const gate = budgetGuard.gate(todayUsedCny());
        if (gate.blocked) {
          const reason =
            gate.cause === "account"
              ? "模型账户不可用（401/402/403），定时任务暂停；任意一次成功调用后自动恢复"
              : `已达今日预算 ¥${dailyCny.toFixed(2)}（估算），定时任务暂停至明日`;
          try {
            await inbox.setStatus(item.id, { status: "failed", error: reason, finishedAtMs: Date.now() });
            runDb.upsertRun({ id: item.id, source: item.source, text: item.text, status: "failed",
              createdAtMs: item.createdAtMs, finishedAtMs: Date.now(),
              reply: null, error: reason.slice(0, 2000) });
            await log.appendMeta({ event: "run-failed", runId: item.id, error: reason });
            if (gate.notice) {
              if (gate.cause === "account") notifyAccountLocked(item.id, reason);
              else notifyBudgetExhausted(item.id);
            }
          } catch (gateErr) {
            console.error(`gah: 预算闸收口失败：${String(gateErr)}`);
          }
          console.error(`gah: run ${item.id.slice(0, 8)} 被预算闸拦下：${reason}`);
          return;
        }
      }
      // 提示词每轮装配；权威时钟随任务正文走（批 1-3：system 字节级稳定，
      // 时钟挪 user 尾部——P-108 权威时钟保留、前缀缓存不再整段作废）
      const systemPrompt = await buildSystemPrompt({ home, skills: contextAdmin.enabledSkills() });
      const bgModel = stateless ? config.provider.backgroundModel?.trim() || undefined : undefined;
      const outcome = await loop.run(base, withClock(item.text, new Date()), item.id, undefined, systemPrompt, bgModel);
      for (const m of outcome.newMessages) await log.appendMessage(m);
      await log.appendMeta({
        event: "run-finished",
        runId: item.id,
        turns: outcome.turns,
        promptTokens: outcome.usage.promptTokens,
      });
      budgetGuard.noteSuccess(); // 任意成功调用解锁账户闸（批 3）
      recordUsage(stateless ? "run-auto" : "run", item.id, outcome.usage);
      // 压缩判据（蓝图 §2.5 批 1-5）：读末轮真实用量（P-120）预测越线 →
      // 先落盘后浓缩；落盘轮带本次 run 的 system 提示（吃缓存）→
      // 压缩后基线以 meta 落账（折叠重置）。无历史 run 无压缩可言
      if (!stateless && compactor.shouldCompact(outcome.lastPromptTokens)) {
        feed.publish("compaction-started", item.id, {
          promptTokens: outcome.lastPromptTokens,
        });
        captureRunEvent(item.id, Date.now(), "compaction-started", {
          promptTokens: outcome.lastPromptTokens,
        });
        const result = await compactor.compact(session.messages(), provider, {
          systemPrompt,
          onUsage: (kind, usage) => recordUsage(kind, item.id, usage),
        });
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
      await log.appendMeta({ event: "run-failed", runId: item.id, error: String(err) });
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
      // 账户闸（批 3）：401/402/403 上锁；每天至多一条托盘通知
      const locked = budgetGuard.noteProviderError(err);
      if (locked.notice) notifyAccountLocked(item.id, String(err));
      console.error(`gah: run ${item.id.slice(0, 8)} 失败：${String(err)}`);
    } finally {
      runCtx.stateless = false; // 模式标记复位（防污染后续 run）
    }
  };

  // 排空循环单飞（批 1-1）：三个入口（入箱回调/30s 拍/冷恢复）共用一个
  // 闸，并发触发让位；配合取即认领，同一条目至多执行一次（P-119 根修）
  const drainQueue = createDrainer(inbox, (item) => serial(() => runWakeItem(item)));
  inbox.onEnqueued = () => {
    void drainQueue();
  };

  // ---- 做梦调度（批 4）：夜间 CRON + 今天没跑过 + 有积压 → 串行链执行。
  // 开跑即写 lastRunAtMs 防重复触发（分钟桶去重同 dispatchUserTasks 口径）；
  // 机器夜里没开机就顺延，游标保证不丢。enabled 默认 false——先网页手动
  // 验收（代决⑦），无误后改 config.json dream.enabled=true 开夜间自动 ----
  const dreamCfg = { ...DEFAULT_DREAM_CONFIG, ...(config.dream ?? {}) };
  let dreamBusy = false;
  let dreamMinuteBucket = "";
  const dreamStart = (trigger: "cron" | "manual"): { ok: boolean; error?: string } => {
    if (dreamBusy) return { ok: false, error: "已有一次做梦在跑" };
    const gate = budgetGuard.gate(todayUsedCny()); // 做梦走批 3 预算闸
    if (gate.blocked) {
      return {
        ok: false,
        error: gate.cause === "account" ? "模型账户不可用（401/402/403）" : "已达今日预算",
      };
    }
    dreamBusy = true;
    void serial(async () => {
      console.log(`gah dream: 开始记忆整备（${trigger}）`);
      const report = await runDreamCycle({
        home,
        provider,
        config: dreamCfg,
        runDb,
        recordUsage,
        feed,
      });
      console.log(
        `gah dream: 完成（${report.chunksProcessed} 块，纠正 ${report.corrected}/新增 ${report.added}/` +
          `归档 ${report.archived}/悬而未决 ${report.unresolved}${report.error ? `，失败：${report.error}` : ""}）`,
      );
    })
      .catch((err) => console.error(`gah dream: 异常：${String(err)}`))
      .finally(() => {
        dreamBusy = false;
      });
    return { ok: true }; // 即发即忘：循环在串行链后台跑，报告经 /dream/status 看
  };
  const dreamTick = (): void => {
    if (!dreamCfg.enabled || dreamBusy) return;
    const now = new Date();
    const bucket = minuteBucketOf(now.getTime());
    if (dreamMinuteBucket === bucket) return; // 同分钟桶去重
    if (!cronMatches(dreamCfg.cron, now)) return;
    dreamMinuteBucket = bucket;
    const st = readDreamState(home);
    if (st.lastRunAtMs && sameLocalDay(st.lastRunAtMs, now.getTime())) return; // 今天跑过
    if (dreamBacklogChars(home, st.cursorTsMs) <= 0) return; // 无积压静默
    writeDreamState(home, { ...st, lastRunAtMs: Date.now() }); // 开跑即写，防重复触发
    dreamStart("cron");
  };
  // 延迟投递节拍（schedule_wake/A3）：30s 一拍，有到期条目才踢排空
  const dueTimer = setInterval(() => {
    if (dispatchUserTasks()) void drainQueue(); // 用户 CRON 到点派发
    if (inbox.hasDue()) void drainQueue();
    dreamTick(); // 做梦调度（CRON + 每日一次 + 积压三重门，批 4）
    rotateIfIdle(); // 分集巡检（stat 毫秒级，红线 6）
    pruneEventsRetained(); // events 保留期巡检（按清理日去重，每天至多真删一次）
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
      const startedAtMs = Date.now();
      // 先落 running 行再进 try（对称 wake 链）：其后任何一步失败都有行可收口
      runDb.upsertRun({ id: runId, source: "chat", text: text.slice(0, 4000), status: "running",
        createdAtMs: startedAtMs, finishedAtMs: null, reply: null, error: null });
      try {
        const systemPrompt = await buildSystemPrompt({ home, skills: contextAdmin.enabledSkills() });
        const outcome = await loop.run(chatSession.messages(), withClock(text, new Date()), runId, onDelta, systemPrompt);
        for (const m of outcome.newMessages) await chatSession.appendMessage(m);
        runDb.upsertRun({ id: runId, source: "chat", text: text.slice(0, 4000), status: "done",
          createdAtMs: startedAtMs, finishedAtMs: Date.now(), reply: outcome.reply.slice(0, 4000), error: null });
        await chatSession.appendMeta({
          event: "chat-episode",
          runId,
          reply: outcome.reply.slice(0, 2000),
        });
        budgetGuard.noteSuccess(); // 对话成功同样解锁账户闸（批 3）
        recordUsage("chat", runId, outcome.usage);
        feed.publish("chat-finished", runId, { reply: outcome.reply.slice(0, 500) });
        lastUsage = {
          runId,
          promptTokens: outcome.usage.promptTokens,
          completionTokens: outcome.usage.completionTokens,
          tsMs: Date.now(),
        };
        void hooks.runAfterRun({
          runId,
          source: "chat",
          userText: text,
          reply: outcome.reply,
          turns: outcome.turns,
        });
        return { reply: outcome.reply, runId };
      } catch (err) {
        // 失败收口（对称 wake 链字段口径）：runs 行落 failed ＋ chat.jsonl 落
        // run-failed 落账——否则异常轮（key 失效/断网）该行永久停留 running；
        // 收口自身失败只记日志不掩盖原错误（原样上抛，网关回 SSE error）
        const locked = budgetGuard.noteProviderError(err);
        if (locked.notice) notifyAccountLocked(runId, String(err));
        const brief = String(err).slice(0, 2000);
        try {
          runDb.upsertRun({ id: runId, source: "chat", text: text.slice(0, 4000), status: "failed",
            createdAtMs: startedAtMs, finishedAtMs: Date.now(), reply: null, error: brief });
        } catch (dbErr) {
          console.error(`gah chat: failed 落账失败：${String(dbErr)}`);
        }
        try {
          await chatSession.appendMeta({ event: "run-failed", runId, error: String(err) });
        } catch (metaErr) {
          console.error(`gah chat: run-failed 落账失败：${String(metaErr)}`);
        }
        throw err;
      }
    });

  await drainQueue(); // 冷恢复的 pending 立即补跑

  // 状态看板提供方（GET /status）：队列/排定/任务/提问/记忆——用户知情权
  const bootMs = Date.now();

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
      // 对话过程」根因；DB 全量持久化——含每轮 assistant-message 全文）；
      // 坏行容错见 db.toTimelineEvents（R5-09：存量非法 JSON 行标 [损坏]，
      // 不再拖垮整条响应 400）
      runEvents: (runId) => {
        const rows = runDb.queryEvents(runId);
        const recent = rows.length > RUN_EVENTS_CAP ? rows.slice(-RUN_EVENTS_CAP) : rows;
        return toTimelineEvents(recent);
      },
      contextList: () => contextAdmin.contextList(),
      contextDelete: (kind, key) => contextAdmin.contextDelete(kind, key),
      contextInject: (text) => contextAdmin.contextInject(text),
      memoryRead: (name) => readMemoryNote(home, name),
      memorySave: (name, content) => saveMemoryNote(home, name, content),
      memoryPin: (rule) => pinMemoryRule(home, rule),
      memoryArchive: (name) => archiveMemoryNote(home, name),
      memorySnapshots: () => ({ snapshots: listMemorySnapshots(home) }),
      memoryRollback: (stamp) => rollbackMemorySnapshot(home, stamp),
      workspaceList: () => listWorkspaceFiles(home),
      workspaceRead: (folder, name) => readWorkspaceNote(home, folder, name),
      workspaceSave: (folder, name, content) => saveWorkspaceNote(home, folder, name, content),
      workspaceMove: (fromFolder, name, toFolder) => moveWorkspaceNote(home, fromFolder, name, toFolder),
      knowledgeSearch: (q) => ({ hits: searchPersonalKnowledge(home, q) }),
      alwaysOnGet: () => {
        const ws = listWorkspaceFiles(home);
        const inboxFolder = ws.folders.find((f) => f.id === "00_Inbox");
        return {
          config: readAlwaysOnConfig(home),
          state: readAlwaysOnState(home),
          stats: {
            inboxCount: inboxFolder?.count ?? 0,
            totalNotes: ws.files.length,
            snapshotCount: listMemorySnapshots(home).length,
          },
        };
      },
      alwaysOnSet: (patch) => ({
        ok: true,
        config: updateAlwaysOnConfig(home, patch as Partial<AlwaysOnConfig>),
      }),
      alwaysOnEvent: async (ev) => {
        const res = await handleAlwaysOnEvent(
          home,
          {
            type: ev.type as AlwaysOnEventType,
            title: typeof ev.title === "string" ? ev.title : undefined,
            detail: typeof ev.detail === "string" ? ev.detail : undefined,
            force: ev.force === true,
          },
          {
            enqueueWake: async (source, text, dedupKey) => {
              const out = await inbox.enqueue(source, text, undefined, dedupKey);
              void drainQueue();
              return out;
            },
            dreamRun: () => {
              if (dreamBusy) return { ok: false, error: "整理任务正在进行中" };
              dreamStart("manual");
              return { ok: true };
            },
            backlogChars: () => dreamBacklogChars(home, readDreamState(home).cursorTsMs),
            inspectBacklog: () => inspectPersonalBacklog(home),
          },
        );
        return res;
      },
      chatHistory: () => ({ messages: chatSession.chatHistoryForUi() }),
      chatBranches: () => chatSession.listBranches(),
      chatBranch: (keepUserTurns, label) => chatSession.branchAtUserTurn(keepUserTurns, label),
      chatCheckout: (branchId) => chatSession.checkoutBranch(branchId),
      hooksList: async () => {
        await hooks.reload();
        return { dir: path.join(home, "hooks"), hooks: hooks.list(), presets: hooks.listPresets() };
      },
      hookPresetToggle: async (presetId, enabled) => {
        const res = await hooks.togglePreset(presetId, enabled);
        return { ...res, presets: hooks.listPresets(), hooks: hooks.list() };
      },
      customRunNow: async (id) => {
        const task = userTasks.get(id);
        if (!task) return { ok: false, error: "任务不存在" };
        const enq = await inbox.enqueue("schedule", task.prompt);
        void drainQueue();
        return { ok: true, id: enq.id, name: task.name };
      },
      workspaceClip: (input) => clipToWorkspace(home, input),
      workspaceImport: (input) => importDroppedFileToWorkspace(home, input),
      meetingStatus: () => ({
        recorder: readRecorderState(home),
        whisper: detectWhisperEngine(home),
        recordings: listMeetingRecordings(home),
      }),
      meetingRecord: (action) => sendRecorderCommand(home, action),
      meetingTranscribe: (fileName) => transcribeMeetingWavOffline(home, fileName),
      meetingSummarize: (title, transcript) =>
        triggerMeetingSummary(title, transcript, async (source, text) => {
          const enq = await inbox.enqueue(source, text);
          void drainQueue();
          return enq;
        }),
      skillsList: () => contextAdmin.skillsList(),
      skillsRefresh: async () => contextAdmin.refreshSkills(),
      skillContent: (name) => contextAdmin.skillContent(name),
      toggleSkill: (name, enabled) => ({ ok: contextAdmin.setSkillEnabled(name, enabled) }),
      mcpList: () => mcpAdmin.mcpList(),
      toggleTool: (name, enabled) => ({ ok: mcpAdmin.setToolEnabled(name, enabled) }),
      mcpServerUpsert: (name, data) => mcpAdmin.mcpServerUpsert(name, data),
      mcpServerDelete: (name) => mcpAdmin.mcpServerDelete(name),
      providerGet: () => providerAdmin.providerGet(),
      providerSet: (patch) => providerAdmin.providerSet(patch),
      providerTest: (patch) => providerAdmin.providerTest(patch),
      modelConfigGet: () => providerAdmin.modelConfigGet(),
      modelConfigSet: (thinking) => providerAdmin.modelConfigSet(thinking),
      openDir: (kind, name) => mcpAdmin.openDir(kind, name),
      promptGet: () => contextAdmin.promptGet(),
      promptSave: (text) => contextAdmin.promptSave(text),
      deleteWakes: (ids) => inbox.deleteIds(ids),
      scheduleGet: () => ({
        builtin: overrides.read(),
        custom: userTasks.all() as unknown[],
      }),
      builtinSet: (patch: Record<string, unknown>) => {
        const written = overrides.write(patch);
        return { written, builtin: overrides.read() };
      },
      customAdd: (name, cron, prompt) => userTasks.add(name, cron, prompt),
      customUpdate: (id, patch) => userTasks.update(id, patch),
      customDelete: (id) => userTasks.remove(id),
      // 用量与费用面板（批 3）：逐行按调用时刻估价（高峰 ×2），按本地日聚合
      usageDaily: (days) => {
        const to = Date.now();
        const from = to - days * 86_400_000;
        const rows = runDb.usageRows(from, to);
        const byDay = new Map<string, {
          requests: number; promptTokens: number; completionTokens: number;
          cacheHitTokens: number; estCny: number;
          byKind: Record<string, { requests: number; estCny: number }>;
        }>();
        for (const r of rows) {
          const day = new Date(r.tsMs);
          const pad = (n: number) => String(n).padStart(2, "0");
          const key = `${day.getFullYear()}-${pad(day.getMonth() + 1)}-${pad(day.getDate())}`;
          let agg = byDay.get(key);
          if (!agg) {
            agg = { requests: 0, promptTokens: 0, completionTokens: 0, cacheHitTokens: 0, estCny: 0, byKind: {} };
            byDay.set(key, agg);
          }
          const cny = estimateCostCny(r, r.tsMs, pricing);
          agg.requests++;
          agg.promptTokens += r.promptTokens;
          agg.completionTokens += r.completionTokens;
          agg.cacheHitTokens += r.cacheHitTokens;
          agg.estCny += cny;
          const kind = (agg.byKind[r.kind] ??= { requests: 0, estCny: 0 });
          kind.requests++;
          kind.estCny += cny;
        }
        const days_out = [...byDay.entries()]
          .sort((a, b) => (a[0] < b[0] ? 1 : -1))
          .map(([day, v]) => ({ day, ...v }));
        const todayKey = (() => {
          const d = new Date();
          const pad = (n: number) => String(n).padStart(2, "0");
          return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}`;
        })();
        const today = days_out.find((d) => d.day === todayKey);
        return {
          days: days_out,
          today: { day: todayKey, usedCny: today?.estCny ?? 0, requests: today?.requests ?? 0 },
          budget: { dailyCny },
          pricing,
        };
      },
      queryRuns: (f) => runDb.queryRuns(f),
      // ---- 做梦（批 4）：手动触发 / 状态 / 报告 ----
      dreamRun: () => dreamStart("manual"),
      dreamStatus: () => {
        const st = readDreamState(home);
        const latest = latestReportFile(home);
        return {
          enabled: dreamCfg.enabled,
          cron: dreamCfg.cron,
          maxChunks: dreamCfg.maxChunks,
          cursorTsMs: st.cursorTsMs,
          lastRunAtMs: st.lastRunAtMs,
          busy: dreamBusy,
          backlogChars: dreamBacklogChars(home, st.cursorTsMs),
          latestReport: latest,
          latestReportBody: latest ? readReportFile(home, latest) : null,
        };
      },
      dreamReport: (file) => {
        const report = readReportFile(home, file);
        return report ? { ok: true, report } : { ok: false, error: "报告不存在或不可读" };
      },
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

main().catch((err) => {
  console.error("gah fatal:", err);
  process.exit(1);
});
