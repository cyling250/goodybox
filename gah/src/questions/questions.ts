// ============================================================
// 提问/延迟决策（蓝图 §3 src/questions）：挂起无超时，回答经 gateway
// 回注为新轮。agent 用 ask_user 工具挂问题 → questions.json 持久 →
// POST /question/answer 回注（新 wake，携带问答上下文续聊）。
// ============================================================

import { promises as fs } from "node:fs";
import { randomUUID } from "node:crypto";

export type QuestionStatus = "pending" | "answered";

export interface QuestionItem {
  id: string;
  text: string; // 问题正文
  context: string; // 挂起时的工作摘要（回注时带给 agent）
  status: QuestionStatus;
  askedAtMs: number;
  answeredAtMs?: number;
  answer?: string;
}

export class QuestionStore {
  private readonly filePath: string;
  private questions: QuestionItem[] = [];
  onChange?: () => void;

  constructor(filePath: string) {
    this.filePath = filePath;
  }

  async load(): Promise<void> {
    try {
      const parsed = JSON.parse(await fs.readFile(this.filePath, "utf8")) as {
        version: number;
        questions: QuestionItem[];
      };
      if (Array.isArray(parsed.questions)) this.questions = parsed.questions;
    } catch {
      this.questions = [];
    }
  }

  all(): readonly QuestionItem[] {
    return this.questions;
  }

  pending(): readonly QuestionItem[] {
    return this.questions.filter((q) => q.status === "pending");
  }

  async ask(text: string, context: string): Promise<QuestionItem> {
    const q: QuestionItem = {
      id: randomUUID(),
      text,
      context,
      status: "pending",
      askedAtMs: Date.now(),
    };
    this.questions.unshift(q);
    await this.save();
    return q;
  }

  /** 回答并生成回注 wake 文本；未找到返回 undefined */
  async answer(id: string, answer: string): Promise<string | undefined> {
    const q = this.get(id);
    if (!q) return undefined;
    q.status = "answered";
    q.answer = answer;
    q.answeredAtMs = Date.now();
    await this.save();
    return `【回注】你此前挂起的问题 ${q.id.slice(0, 8)} 已有用户回答。\n` +
      `问题：${q.text}\n回答：${answer}\n` +
      "（挂起时的工作摘要：…略。请基于该回答继续处理并向用户汇报结果。）";
  }

  get(id: string): QuestionItem | undefined {
    return this.questions.find((q) => q.id === id);
  }

  private async save(): Promise<void> {
    const body = JSON.stringify({ version: 1, questions: this.questions }, null, 2);
    const tmp = this.filePath + ".tmp";
    await fs.writeFile(tmp, body, "utf8");
    await fs.rename(tmp, this.filePath);
    this.onChange?.();
  }
}
