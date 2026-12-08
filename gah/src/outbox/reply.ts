// ============================================================
// outbox 回复落盘（T-108 M3 追加，用户知情权闭环）：手动派活/回注续办
// 的 run 完成后，答复自动写 outbox/（一事一文件）→ AgentOutboxModule
// 托盘气泡送达（用户不必守着网页才知道「干的怎么样」）。task 源不走此
// 路径——任务状态在任务页可见，避免双通道打扰。
// 失败落盘（可观测性追加）：三件套定时 run 失败时同样一事一文件 → 气泡
// 送达——成功静默（频率上每小时三拍，成功不打扰），失败必须让人知道。
// ============================================================

import { mkdirSync, writeFileSync } from "node:fs";
import path from "node:path";

const REPLY_BODY_CAP = 4000;
const FAILURE_BODY_CAP = 2000;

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

/** 写「失败-<kind>-<runId8>.md」（文件名即气泡标题）；返回文件名 */
export function writeOutboxFailure(home: string, kind: string, runId: string, error: string): string {
  const dir = path.join(home, "outbox");
  mkdirSync(dir, { recursive: true });
  const name = `失败-${kind}-${runId.slice(0, 8)}.md`;
  const body =
    `# ${kind}定时任务失败（run ${runId.slice(0, 8)}）\n\n` +
    `时间：${new Date().toLocaleString("zh-CN")}\n\n` +
    "```\n" +
    error.trim().slice(0, FAILURE_BODY_CAP) +
    "\n```\n";
  writeFileSync(path.join(dir, name), body, "utf8");
  return name;
}

/** 写「通知-<kind>-<runId8>.md」（批 3 预算熔断托盘通知；文件名即气泡标题，
 *  AgentOutboxModule 只过滤 *.md 无前缀白名单——已核对）；返回文件名 */
export function writeOutboxNotice(
  home: string,
  kind: string,
  runId: string,
  body: string,
): string {
  const dir = path.join(home, "outbox");
  mkdirSync(dir, { recursive: true });
  const name = `通知-${kind}-${runId.slice(0, 8)}.md`;
  const out =
    `# ${kind}（run ${runId.slice(0, 8)}）\n\n` +
    `时间：${new Date().toLocaleString("zh-CN")}\n\n` +
    body.trim().slice(0, FAILURE_BODY_CAP) +
    "\n";
  writeFileSync(path.join(dir, name), out, "utf8");
  return name;
}
