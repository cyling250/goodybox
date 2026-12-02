// ============================================================
// 记忆脚手架（R-04 精神移植，T-108 M3 追加）：MEMORY.md 仅缺才建——种子
// 给 agent 自我定位与「工作状态在哪看」的指引，解决「记忆为空」的第一
// 印象问题。已有记忆永不触碰（always-on 计划铁律）。
// ============================================================

import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import path from "node:path";

export function memorySeedText(now: Date): string {
  return (
    "# MEMORY.md —— 管家主档（每轮开头自动注入前 200 行）\n\n" +
    "> 你（GAH 管家）的持久记忆索引：重要状态随手写进本文件或 memory/ 主题文件；\n" +
    "> 过时内容剪切式移 memory/archive/（原文保留，不删历史）。\n\n" +
    "## 自我定位\n" +
    "- 你是 GoodyBox 管家（GAH），常驻 Windows 工具箱应用，家目录 %LOCALAPPDATA%/GoodyBox/gah\n" +
    "- 与用户对话走三视图「对话」页；自主工作的产出在「动态」页，用户委派在「任务」页\n" +
    "- 需要用户知道的事写工作区 outbox/（一事一文件）——用户会收到托盘气泡\n" +
    "- 能力面：工作区工具（fs/grep/shell）+ ask_user/schedule_wake + goodybox_* 31 件域工具（越界唯一通道）\n\n" +
    "## 当前状态\n" +
    `- 种子创建于 ${now.toLocaleDateString("zh-CN")}（此后由你自行维护：新近完成的事写在这里，过时剪切归档）\n`
  );
}

/** 仅缺才建 memory/MEMORY.md；返回是否新建（观测用） */
export function ensureMemorySeed(home: string, now = new Date()): boolean {
  const dir = path.join(home, "memory");
  const file = path.join(dir, "MEMORY.md");
  if (existsSync(file)) return false;
  mkdirSync(dir, { recursive: true });
  writeFileSync(file, memorySeedText(now), "utf8");
  return true;
}

/** 记忆主档行数（无文件=0；/status 看板用） */
export function memoryLineCount(home: string): number {
  const file = path.join(home, "memory", "MEMORY.md");
  if (!existsSync(file)) return 0;
  return readFileSync(file, "utf8").split("\n").length;
}
