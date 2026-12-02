// ============================================================
// GAH 入口：家目录装配 → 单实例检查 → 网关起服 → 收件箱排空循环。
// stdout 捕获行「gah gateway: <url>?token=…」是 GoodyBox GahModule
// 的对接协议（对齐 DSH「dsh web: …」先例）。
// 家目录：GAH_HOME 环境变量（GoodyBox 注入 %LOCALAPPDATA%/GoodyBox/gah），
// 缺省 ~/.gah（独立开发调试用）。
// ============================================================

import { existsSync, mkdirSync, readFileSync, unlinkSync, writeFileSync } from "node:fs";
import os from "node:os";
import path from "node:path";
import { ApprovalGate, withApproval } from "./approval/policy.ts";
import { Compactor } from "./compaction/compaction.ts";
import { loadConfig } from "./config/config.ts";
import { Feed } from "./feed/feed.ts";
import { startGateway } from "./gateway/server.ts";
import { AgentLoop } from "./loop/loop.ts";
import { McpManager } from "./mcp/client.ts";
import { createGrepTool } from "./tools/grep.ts";
import { createShellTool } from "./tools/shell.ts";
import { buildSystemPrompt } from "./prompt/prompt.ts";
import { OpenAiCompatProvider } from "./provider/provider.ts";
import { WakeInbox } from "./session/inbox.ts";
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
  const apiKey = process.env[config.provider.apiKeyEnv] ?? "";
  if (!apiKey) {
    console.error(
      `gah: 未设置 ${config.provider.apiKeyEnv}（GoodyBox 经环境变量注入，` +
        `蓝图 §4 凭据不落盘）——网关照常起服，模型调用将失败`,
    );
  }

  const skills = await loadSkills(config.skillsRoot ?? path.join(home, "skills"));
  const systemPrompt = await buildSystemPrompt({ home, skills });
  const feed = new Feed();
  const session = new JsonlSession(path.join(home, "session.jsonl"));
  await session.load();
  const inbox = new WakeInbox(path.join(home, "wake.jsonl"));
  await inbox.load();

  const provider = new OpenAiCompatProvider({
    baseURL: config.provider.baseURL,
    apiKey,
    model: config.provider.model,
  });

  // 工具面：内置围栏三件（fs/grep/shell）+ MCP 域工具（越界能力唯一通道，
  // 蓝图 §1），全部过审批闸（M1 规则引擎：白名单放行，卡片应答 M2 接入）。
  // server 路径三级解析：config.mcp.command → GAH_MCP_SERVER（GoodyBox 注入
  // exe 同目录口径）→ 缺省不接入（启动日志明示）
  const approvalGate = new ApprovalGate();
  const tools = [createFsTool(home), createGrepTool(home), createShellTool(home)].map(
    (t) => withApproval(t, approvalGate),
  );
  const mcpCommand = config.mcp.command || process.env.GAH_MCP_SERVER || "";
  let mcpManager: McpManager | null = null;
  if (mcpCommand) {
    mcpManager = new McpManager({ command: mcpCommand });
    try {
      const mcpTools = await mcpManager.start();
      tools.push(...mcpTools.map((t) => withApproval(t, approvalGate)));
      console.log(`gah mcp: ${mcpTools.length} 件域工具已接入（${mcpCommand}）`);
    } catch (err) {
      console.error(`gah mcp: 域工具接入失败（仅内置工具可用）：${String(err)}`);
      await mcpManager.close().catch(() => {});
      mcpManager = null;
    }
  } else {
    console.error("gah mcp: 未配置 MCP server（GAH_MCP_SERVER / config.mcp.command）——仅内置工具可用");
  }

  const loop = new AgentLoop(provider, tools, {
    maxTurns: config.maxTurns,
    turnTimeoutMs: config.turnTimeoutMs,
    systemPrompt,
    onEvent: (e) => feed.publish(e.type, e.runId, e.data),
  });
  const compactor = new Compactor({ contextTokens: config.provider.contextTokens }, [
    createFsTool(home),
  ]);

  // 队列串行排空：一个智能体一条工作时间线（蓝图 §2 原则②）。
  // 每条 wake 一次 run；base 消息 = 会话全量（长会话压缩 M1 接入）
  let busy = false;
  const processQueue = async (): Promise<void> => {
    if (busy) return;
    busy = true;
    try {
      for (;;) {
        const item = inbox.takeNextPending();
        if (!item) break;
        await inbox.setStatus(item.id, { status: "running", startedAtMs: Date.now() });
        try {
          const outcome = await loop.run(session.messages(), item.text, item.id);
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
            const result = await compactor.compact(session.messages(), provider);
            await session.appendCompacted(result.messages);
            feed.publish("compaction-finished", item.id, {
              dropped: result.droppedCount,
              checkpointLength: result.checkpoint.length,
            });
            console.log(
              `gah: 压缩完成（浓缩 ${result.droppedCount} 条，checkpoint ${result.checkpoint.length} 字）`,
            );
          }
          await inbox.setStatus(item.id, { status: "done", finishedAtMs: Date.now() });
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
          console.error(`gah: run ${item.id.slice(0, 8)} 失败：${String(err)}`);
        }
      }
    } finally {
      busy = false;
    }
  };
  inbox.onEnqueued = () => {
    void processQueue();
  };
  await processQueue(); // 冷恢复的 pending 立即补跑

  const gateway = await startGateway({ port: config.gatewayPort, feed, inbox });
  console.log(`gah gateway: ${gateway.url}`);
  console.log(`gah home: ${home}`);

  const shutdown = (): void => {
    try {
      unlinkSync(pidFile);
    } catch {
      // 已被并发收口
    }
    void mcpManager?.close().catch(() => {});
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
