// ============================================================
// 任务持久对象 + 状态机（蓝图 §2 视图三）：任务的载体是持久对象，不是
// 聊天记录。状态机：已受理 accepted → 执行中 running → 待确认 review →
// 完成 done / 失败 failed（用户确认经 gateway，v1 语义）。
// 存储：tasks.json 整档原子写（QSaveFile 同款口径，档小）。
// ============================================================

import { promises as fs } from "node:fs";
import { randomUUID } from "node:crypto";

export type TaskStatus = "accepted" | "running" | "review" | "done" | "failed";

export interface TaskItem {
  id: string;
  title: string;
  detail: string;
  status: TaskStatus;
  createdAtMs: number;
  updatedAtMs: number;
  runId?: string; // 关联执行轮
  result?: string; // 终态摘要（执行完成/失败原因）
}

const WRITE_RETRIES = 3;

export class TaskStore {
  private readonly filePath: string;
  private tasks: TaskItem[] = [];
  onChange?: () => void;

  constructor(filePath: string) {
    this.filePath = filePath;
  }

  /** 冷恢复；坏档不炸（返回空面——与坏档不碰纪律一致，绝不覆写坏档） */
  async load(): Promise<void> {
    try {
      const raw = await fs.readFile(this.filePath, "utf8");
      const parsed = JSON.parse(raw) as { version: number; tasks: TaskItem[] };
      if (Array.isArray(parsed.tasks)) this.tasks = parsed.tasks;
    } catch {
      this.tasks = []; // 首启或坏档：空面（下次保存会写新档）
    }
  }

  all(): readonly TaskItem[] {
    return this.tasks;
  }

  get(id: string): TaskItem | undefined {
    return this.tasks.find((t) => t.id === id);
  }

  async create(title: string, detail: string): Promise<TaskItem> {
    const now = Date.now();
    const task: TaskItem = {
      id: randomUUID(),
      title,
      detail,
      status: "accepted",
      createdAtMs: now,
      updatedAtMs: now,
    };
    this.tasks.unshift(task);
    await this.save();
    return task;
  }

  async setStatus(id: string, status: TaskStatus, patch: Partial<TaskItem> = {}): Promise<void> {
    const task = this.get(id);
    if (!task) return;
    Object.assign(task, patch, { status, updatedAtMs: Date.now() });
    await this.save();
  }

  private async save(): Promise<void> {
    // 原子替换：tmp + rename（进程内单线程序列化，无并发写）
    const body = JSON.stringify({ version: 1, tasks: this.tasks }, null, 2);
    for (let i = 0; i < WRITE_RETRIES; i++) {
      try {
        const tmp = this.filePath + ".tmp";
        await fs.writeFile(tmp, body, "utf8");
        await fs.rename(tmp, this.filePath);
        this.onChange?.();
        return;
      } catch (err) {
        if (i === WRITE_RETRIES - 1) throw err;
      }
    }
  }
}

/** 唤醒文本框架：任务经收件表进 agent 上下文（视图三→事件流单桥） */
export function taskWakeText(task: TaskItem): string {
  return `【任务 ${task.id.slice(0, 8)}】${task.title}\n${task.detail}\n` +
    "（执行完成后把成果摘要交回；有问题用 ask_user 挂起提问。）";
}
