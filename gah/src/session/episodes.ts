// ============================================================
// 对话分集/归档（架构核对 A-1 修复，蓝图 §2）：对话是有始有终的 episode
// ——按空闲时长分集；**归档不经压缩**（对话集结束直接归档）。chat.jsonl
// mtime 即最后对话时刻；归档=移 chat/archive/chat-<时刻>.jsonl，新集从空
// 开始。冷恢复语义不变（归档件仍可 JSONL 读回考据）。
// ============================================================

import { existsSync, mkdirSync, renameSync, statSync } from "node:fs";
import path from "node:path";

export const DEFAULT_CHAT_IDLE_MINUTES = 30;

/** 空闲超阈值即分集（上一集已「结束」） */
export function shouldRotateChat(
  lastModifiedMs: number,
  nowMs: number,
  idleMinutes: number = DEFAULT_CHAT_IDLE_MINUTES,
): boolean {
  return nowMs - lastModifiedMs >= idleMinutes * 60_000;
}

export interface ChatPaths {
  chatPath: string; // chat.jsonl
  archiveDir: string; // chat/archive/
}

export function chatPaths(home: string): ChatPaths {
  return {
    chatPath: path.join(home, "chat.jsonl"),
    archiveDir: path.join(home, "chat", "archive"),
  };
}

function stamp(now: Date): string {
  const pad = (n: number, w = 2) => String(n).padStart(w, "0");
  return (
    `${now.getFullYear()}${pad(now.getMonth() + 1)}${pad(now.getDate())}` +
    `-${pad(now.getHours())}${pad(now.getMinutes())}${pad(now.getSeconds())}`
  );
}

/**
 * 归档当前对话集：chat.jsonl → chat/archive/chat-<时刻>.jsonl。
 * 仅存在且非空才动；返回归档文件名或 null（无可归档/首启）。
 */
export function rotateChatEpisode(home: string, now = new Date()): string | null {
  const { chatPath, archiveDir } = chatPaths(home);
  if (!existsSync(chatPath)) return null;
  if (statSync(chatPath).size === 0) return null; // 空集无可归档
  mkdirSync(archiveDir, { recursive: true });
  const name = `chat-${stamp(now)}.jsonl`;
  renameSync(chatPath, path.join(archiveDir, name));
  return name;
}
