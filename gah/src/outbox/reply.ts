// ============================================================
// outbox 回复落盘（T-108 M3 追加，用户知情权闭环）：手动派活/回注续办
// 的 run 完成后，答复自动写 outbox/（一事一文件）→ AgentOutboxModule
// 托盘气泡送达（用户不必守着网页才知道「干的怎么样」）。task 源不走此
// 路径——任务状态在任务页可见，避免双通道打扰。
// ============================================================

import { mkdirSync, writeFileSync } from "node:fs";
import path from "node:path";

const REPLY_BODY_CAP = 4000;

/** 写「回复-<runId8>.md」；返回文件名（写入失败抛错由调用方记 feed） */
export function writeOutboxReply(home: string, runId: string, source: string, reply: string): string {
  const dir = path.join(home, "outbox");
  mkdirSync(dir, { recursive: true });
  const name = `回复-${runId.slice(0, 8)}.md`;
  const body =
    `# 手动派活回复（来源 ${source}，run ${runId.slice(0, 8)}）\n\n` +
    reply.trim().slice(0, REPLY_BODY_CAP) +
    (reply.length > REPLY_BODY_CAP ? "\n…[已截断，全文见会话]" : "") +
    "\n";
  writeFileSync(path.join(dir, name), body, "utf8");
  return name;
}
