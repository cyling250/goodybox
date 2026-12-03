// ============================================================
// 用户自定义自动化任务存储（T-109 第三批）：user-tasks.json（原子写）。
// CRON 五段表达式 + 提示词全文；上限 20 条（防滥用，需求单代决）。
// 谁都不许改的是「收件箱条目」与「内置任务内容」——自定义任务本身是用户
// 亲笔定义的，完整 CRUD 开放。
// ============================================================

import { existsSync, mkdirSync, readFileSync, renameSync, writeFileSync } from "node:fs";
import path from "node:path";
import { parseCron } from "./cron.ts";

export interface UserTask {
  id: string;
  name: string;
  cron: string;
  prompt: string;
  enabled: boolean;
  createdAtMs: number;
  lastFireMs?: number;
}

export const USER_TASKS_CAP = 20;

export class UserTaskStore {
  private readonly filePath: string;
  private tasks: UserTask[] = [];
  onChange?: () => void;

  constructor(filePath: string) {
    this.filePath = filePath;
  }

  load(): void {
    try {
      const dir = path.dirname(this.filePath);
      mkdirSync(dir, { recursive: true });
      const parsed = JSON.parse(readFileSync(this.filePath, "utf8")) as {
        version: number;
        tasks: UserTask[];
      };
      if (Array.isArray(parsed.tasks)) this.tasks = parsed.tasks;
    } catch {
      this.tasks = [];
    }
  }

  all(): readonly UserTask[] {
    return this.tasks;
  }

  get(id: string): UserTask | undefined {
    return this.tasks.find((t) => t.id === id);
  }

  add(name: string, cron: string, prompt: string, now = new Date()): UserTask {
    if (!name.trim()) throw new Error("名称不能为空");
    if (!prompt.trim()) throw new Error("提示词不能为空");
    parseCron(cron); // 合法性前置校验
    if (this.tasks.length >= USER_TASKS_CAP) {
      throw new Error(`自定义任务已达上限 ${USER_TASKS_CAP} 条`);
    }
    const task: UserTask = {
      id: crypto.randomUUID(),
      name: name.trim(),
      cron,
      prompt: prompt.trim(),
      enabled: true,
      createdAtMs: now.getTime(),
    };
    this.tasks.push(task);
    this.save();
    return task;
  }

  update(
    id: string,
    patch: { name?: string; cron?: string; prompt?: string; enabled?: boolean },
  ): void {
    const task = this.get(id);
    if (!task) throw new Error("任务不存在");
    if (patch.cron !== undefined) parseCron(patch.cron);
    if (patch.name !== undefined) task.name = patch.name.trim() || task.name;
    if (patch.cron !== undefined) task.cron = patch.cron;
    if (patch.prompt !== undefined && patch.prompt.trim()) task.prompt = patch.prompt.trim();
    if (patch.enabled !== undefined) task.enabled = patch.enabled;
    this.save();
  }

  remove(id: string): boolean {
    const before = this.tasks.length;
    this.tasks = this.tasks.filter((t) => t.id !== id);
    if (this.tasks.length !== before) {
      this.save();
      return true;
    }
    return false;
  }

  markFired(id: string, ms: number): void {
    const task = this.get(id);
    if (!task) return;
    task.lastFireMs = ms;
    this.save();
  }

  private save(): void {
    mkdirSync(path.dirname(this.filePath), { recursive: true });
    const body = JSON.stringify({ version: 1, tasks: this.tasks }, null, 2);
    const tmp = this.filePath + ".tmp";
    writeFileSync(tmp, body, "utf8");
    renameSync(tmp, this.filePath);
    this.onChange?.();
  }
}
