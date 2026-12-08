// ============================================================
// 内置 agent 交互工具（M2 三原语的工具面）：
//   ask_user     —— 挂起提问（无超时），回答经 gateway 回注为新轮
//   schedule_wake —— 定时唤醒（durable 收件表延迟投递），A3 follow-up 底座
// ============================================================

import type { Tool } from "../loop/loop.ts";
import type { QuestionStore } from "../questions/questions.ts";
import type { WakeInbox } from "../session/inbox.ts";
import type { ToolSpec } from "../provider/types.ts";

const MIN_DELAY_MINUTES = 0.05; // 3s 下限（验收演示可短延时）
const MAX_DELAY_MINUTES = 7 * 24 * 60; // 一周上限

export function createAskUserTool(questions: QuestionStore): Tool {
  const spec: ToolSpec = {
    name: "ask_user",
    description:
      "向用户挂起提问（挂起无超时）：问题入队后本次工作暂停，用户的回答会作为" +
      "新事件回注，届时你再继续。只对真正需要用户拍板的事使用，能自查的不问。",
    parameters: {
      type: "object",
      properties: {
        question: { type: "string", description: "问题正文（自足、可独立理解）" },
      },
      required: ["question"],
    },
  };

  async function execute(argsText: string): Promise<string> {
    let args: { question?: string };
    try {
      args = JSON.parse(argsText) as typeof args;
    } catch {
      return "错误：入参不是合法 JSON";
    }
    if (!args.question || !args.question.trim()) return "错误：缺少 question";
    const q = await questions.ask(args.question.trim(), "（挂起时上下文见会话历史）");
    return (
      `【已挂起】问题 ${q.id.slice(0, 8)} 已交付用户（卡片将弹出）。本次工作到此` +
      "暂停，等用户回答回注后再继续；不要重复提问，也不要自行猜测答案往下做。"
    );
  }

  return { spec, execute };
}

export function createScheduleWakeTool(
  inbox: WakeInbox,
  opts?: { stateless?: () => boolean },
): Tool {
  const spec: ToolSpec = {
    name: "schedule_wake",
    description:
      "设定时唤醒（follow-up）：delayMinutes 分钟后把一条事件投回自己的收件表" +
      "（durable，进程重启不丢）。适合「两小时后提醒我」「明早检查」类任务；" +
      "提醒正文写清楚到时要做什么。",
    parameters: {
      type: "object",
      properties: {
        delayMinutes: { type: "number", description: "延迟分钟数（0.05~10080）" },
        text: { type: "string", description: "到时投回的事件正文" },
      },
      required: ["delayMinutes", "text"],
    },
  };

  async function execute(argsText: string): Promise<string> {
    let args: { delayMinutes?: number; text?: string };
    try {
      args = JSON.parse(argsText) as typeof args;
    } catch {
      return "错误：入参不是合法 JSON";
    }
    const delayMinutes = Number(args.delayMinutes);
    if (!Number.isFinite(delayMinutes) || delayMinutes <= 0) {
      return "错误：delayMinutes 需为正数";
    }
    if (!args.text || !args.text.trim()) return "错误：缺少 text";
    const clamped = Math.min(Math.max(delayMinutes, MIN_DELAY_MINUTES), MAX_DELAY_MINUTES);
    const deliverAtMs = Date.now() + clamped * 60_000;
    // 无历史模式继承（T-127 批 1-2）：stateless 回调由 main 注入（读当前
    // run 的模式）——无历史 run 排定的后续唤醒继续无历史，不回主时间线
    const item = await inbox.enqueue(
      "schedule",
      args.text.trim(),
      deliverAtMs,
      undefined,
      opts?.stateless?.(),
    );
    return (
      `已排定唤醒（id ${item.id.slice(0, 8)}，约 ${clamped} 分钟后）：${args.text.trim()}`
    );
  }

  return { spec, execute };
}
