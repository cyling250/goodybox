// ============================================================
// alwayson/alwayson.ts：Windows Always-On 智能守护配置与事件引擎。
//
// 设计原则（面向普通个人用户，零门槛、零黑箱）：
// 1. 开关配置单一真相源：<gahHome>/alwayson.json（原子落盘，C++ 宿主通过
//    QFileSystemWatcher 实时热感知，改完开关无需重启任何进程）；
// 2. 默认开「早起晨报 / 锁屏自动整理 / 下载桌面新文件摘要 / 全屏专注免打扰」，
//    默认关「剪贴板灵感收集」（需用户显式开启，带隐私防火墙）；
// 3. 晨报按自然日幂等（一天最多 1 次）、锁屏整理带 2 小时冷却与积压门槛，
//    绝不空转烧 Token、绝不频繁弹气泡打扰。
// ============================================================

import { existsSync, mkdirSync, readFileSync, renameSync, writeFileSync } from "node:fs";
import path from "node:path";

export interface AlwaysOnConfig {
  /** 每天首次唤醒/解锁电脑时，汇总今日待办与重要消息 */
  morningBrief: boolean;
  /** 锁屏离开时，后台静默整理对话记忆（带 2 小时冷却） */
  lockDream: boolean;
  /** 监听下载与桌面目录，新文档落地时记录摘要到 00_Inbox（绝不移动原文件） */
  fileTriage: boolean;
  /** 全屏开会/看剧/游戏时自动静音，退出全屏后再汇总送达 */
  focusDnd: boolean;
  /** 锁屏离开电脑时，把重要管家通知经 E2EE 端到端加密推送到手机 */
  lockNotifyForward: boolean;
  /** 复制长段笔记或链接时自动收集到 00_Inbox（默认关，内置密码软件黑名单） */
  clipboardCapture: boolean;
}

export type AlwaysOnEventType =
  | "morning_brief"
  | "lock_dream"
  | "focus_review"
  | "weekly_review"
  | "file_landed"
  | "clipboard_saved"
  | "dnd_deferred";

export interface AlwaysOnEventEntry {
  tsMs: number;
  type: AlwaysOnEventType;
  title: string;
  detail: string;
  outcome: string;
}

export interface AlwaysOnState {
  lastMorningBriefDate: string;
  lastLockDreamMs: number;
  recentEvents: AlwaysOnEventEntry[];
}

export const DEFAULT_ALWAYSON_CONFIG: AlwaysOnConfig = {
  morningBrief: true,
  lockDream: true,
  fileTriage: true,
  focusDnd: true,
  lockNotifyForward: true,
  clipboardCapture: false,
};

const MAX_EVENTS = 30;
const LOCK_DREAM_COOLDOWN_MS = 2 * 60 * 60 * 1000; // 2 小时冷却
const LOCK_DREAM_MIN_BACKLOG_CHARS = 200;

function localDateKey(now = new Date()): string {
  const y = now.getFullYear();
  const m = String(now.getMonth() + 1).padStart(2, "0");
  const d = String(now.getDate()).padStart(2, "0");
  return `${y}-${m}-${d}`;
}

function atomicWriteJson(file: string, data: unknown): void {
  mkdirSync(path.dirname(file), { recursive: true });
  const tmp = `${file}.tmp.${process.pid}.${Date.now()}`;
  writeFileSync(tmp, JSON.stringify(data, null, 2) + "\n", "utf8");
  renameSync(tmp, file);
}

export function alwaysOnConfigPath(home: string): string {
  return path.join(home, "alwayson.json");
}

export function alwaysOnStatePath(home: string): string {
  return path.join(home, "alwayson-state.json");
}

export function readAlwaysOnConfig(home: string): AlwaysOnConfig {
  const file = alwaysOnConfigPath(home);
  if (!existsSync(file)) return { ...DEFAULT_ALWAYSON_CONFIG };
  try {
    const raw = JSON.parse(readFileSync(file, "utf8")) as Record<string, unknown>;
    return {
      morningBrief: typeof raw.morningBrief === "boolean" ? raw.morningBrief : DEFAULT_ALWAYSON_CONFIG.morningBrief,
      lockDream: typeof raw.lockDream === "boolean" ? raw.lockDream : DEFAULT_ALWAYSON_CONFIG.lockDream,
      fileTriage: typeof raw.fileTriage === "boolean" ? raw.fileTriage : DEFAULT_ALWAYSON_CONFIG.fileTriage,
      focusDnd: typeof raw.focusDnd === "boolean" ? raw.focusDnd : DEFAULT_ALWAYSON_CONFIG.focusDnd,
      lockNotifyForward:
        typeof raw.lockNotifyForward === "boolean"
          ? raw.lockNotifyForward
          : DEFAULT_ALWAYSON_CONFIG.lockNotifyForward,
      clipboardCapture: typeof raw.clipboardCapture === "boolean" ? raw.clipboardCapture : DEFAULT_ALWAYSON_CONFIG.clipboardCapture,
    };
  } catch {
    return { ...DEFAULT_ALWAYSON_CONFIG };
  }
}

export function ensureAlwaysOnConfig(home: string): AlwaysOnConfig {
  const file = alwaysOnConfigPath(home);
  const cfg = readAlwaysOnConfig(home);
  if (!existsSync(file)) {
    atomicWriteJson(file, cfg);
  }
  return cfg;
}

export function updateAlwaysOnConfig(home: string, patch: Partial<AlwaysOnConfig>): AlwaysOnConfig {
  const cur = readAlwaysOnConfig(home);
  const next: AlwaysOnConfig = {
    morningBrief: typeof patch.morningBrief === "boolean" ? patch.morningBrief : cur.morningBrief,
    lockDream: typeof patch.lockDream === "boolean" ? patch.lockDream : cur.lockDream,
    fileTriage: typeof patch.fileTriage === "boolean" ? patch.fileTriage : cur.fileTriage,
    focusDnd: typeof patch.focusDnd === "boolean" ? patch.focusDnd : cur.focusDnd,
    lockNotifyForward: typeof patch.lockNotifyForward === "boolean" ? patch.lockNotifyForward : cur.lockNotifyForward,
    clipboardCapture: typeof patch.clipboardCapture === "boolean" ? patch.clipboardCapture : cur.clipboardCapture,
  };
  atomicWriteJson(alwaysOnConfigPath(home), next);
  return next;
}

export function readAlwaysOnState(home: string): AlwaysOnState {
  const file = alwaysOnStatePath(home);
  if (!existsSync(file)) {
    return { lastMorningBriefDate: "", lastLockDreamMs: 0, recentEvents: [] };
  }
  try {
    const raw = JSON.parse(readFileSync(file, "utf8")) as Partial<AlwaysOnState>;
    return {
      lastMorningBriefDate: typeof raw.lastMorningBriefDate === "string" ? raw.lastMorningBriefDate : "",
      lastLockDreamMs: typeof raw.lastLockDreamMs === "number" ? raw.lastLockDreamMs : 0,
      recentEvents: Array.isArray(raw.recentEvents) ? raw.recentEvents.slice(0, MAX_EVENTS) : [],
    };
  } catch {
    return { lastMorningBriefDate: "", lastLockDreamMs: 0, recentEvents: [] };
  }
}

function saveAlwaysOnState(home: string, st: AlwaysOnState): void {
  st.recentEvents = st.recentEvents.slice(0, MAX_EVENTS);
  atomicWriteJson(alwaysOnStatePath(home), st);
}

export interface AlwaysOnEventInput {
  type: AlwaysOnEventType;
  title?: string;
  detail?: string;
  force?: boolean;
}

export interface AlwaysOnCallbacks {
  enqueueWake: (source: string, text: string, dedupKey?: string) => Promise<{ id: string }>;
  dreamRun: () => { ok: boolean; error?: string };
  backlogChars: () => number;
  inspectBacklog?: () => { inboxCount: number; staleProjects: Array<{ name: string; idleDays: number }> };
  now?: () => Date;
}

export async function handleAlwaysOnEvent(
  home: string,
  input: AlwaysOnEventInput,
  cb: AlwaysOnCallbacks,
): Promise<{ accepted: boolean; skipped?: string; event: AlwaysOnEventEntry }> {
  const now = cb.now ? cb.now() : new Date();
  const tsMs = now.getTime();
  const today = localDateKey(now);
  const cfg = readAlwaysOnConfig(home);
  const st = readAlwaysOnState(home);

  const pushEvent = (title: string, detail: string, outcome: string): AlwaysOnEventEntry => {
    const entry: AlwaysOnEventEntry = { tsMs, type: input.type, title, detail, outcome };
    st.recentEvents.unshift(entry);
    saveAlwaysOnState(home, st);
    return entry;
  };

  if (input.type === "morning_brief") {
    if (!input.force && !cfg.morningBrief) {
      const ev = pushEvent("早起晨报", "已关闭自动晨报", "已跳过");
      return { accepted: false, skipped: "disabled", event: ev };
    }
    if (!input.force && st.lastMorningBriefDate === today) {
      const ev = pushEvent("早起晨报", `${today} 晨报已生成过`, "今日已执行");
      return { accepted: false, skipped: "already_today", event: ev };
    }
    const backlogInfo = cb.inspectBacklog ? cb.inspectBacklog() : { inboxCount: 0, staleProjects: [] };
    const staleHint =
      backlogInfo.staleProjects.length > 0
        ? `3. 温柔提醒我以下超 7 天未推进的项目：${backlogInfo.staleProjects
            .slice(0, 3)
            .map((p) => `${p.name}（已静置 ${p.idleDays} 天）`)
            .join("、")}；\n`
        : "";
    const inboxHint =
      backlogInfo.inboxCount >= 5
        ? `（当前 00_Inbox 已积压 ${backlogInfo.inboxCount} 份文档，可顺带提醒我找空一键整理）`
        : "";
    const prompt =
      `请为我生成一份简明清晰的「今日晨报」（${today}）：\n` +
      `1. 用 goodybox-cli 查看今日待办（todo_list），列出最重要的 3~5 项；\n` +
      `2. 扫一眼 workspace/00_Inbox 是否有待整理的新笔记或新文件${inboxHint}；\n` +
      staleHint +
      `最后用 6~9 行极简中文把今日重点写进 outbox/今日晨报-${today}.md，让我一眼看明白今天先做什么。`;
    const dedup = input.force ? undefined : `alwayson-morning-${today}`;
    await cb.enqueueWake("alwayson", prompt, dedup);
    st.lastMorningBriefDate = today;
    const ev = pushEvent("早起晨报", input.detail || `已安排生成 ${today} 今日晨报`, "已触发管家");
    return { accepted: true, event: ev };
  }

  if (input.type === "focus_review") {
    const prompt =
      `请为我生成一份「今日专注复盘」（${today}）：\n` +
      `1. 用 shell 执行 \`"%GOODYBOX_CLI%" activity_daily\` 查看今日电脑使用轨迹与专注分布；\n` +
      `2. 用 shell 执行 \`"%GOODYBOX_CLI%" todo_list\` 对照今日待办完成情况；\n` +
      `3. 总结今日高价值产出、时间花在哪、明日最重要的 1 件事，保存到 workspace/20_Wiki/复盘-${today}.md；\n` +
      `4. 再把 5 行精华摘要写进 outbox/今日专注复盘-${today}.md 弹窗汇报给我。`;
    await cb.enqueueWake("alwayson", prompt);
    const ev = pushEvent("今日专注复盘", input.detail || `已安排生成 ${today} 专注复盘并存入知识库`, "已触发管家");
    return { accepted: true, event: ev };
  }

  if (input.type === "weekly_review") {
    const prompt =
      `请为我生成一份「本周个人效率与知识周报」（截至 ${today}）：\n` +
      `1. 浏览 workspace/20_Wiki/ 下近 7 天的复盘笔记、workspace/10_Projects/ 的项目进展与 workspace/00_Inbox/ 待理内容；\n` +
      `2. 结合 goodybox-cli digest_list 与 todo_list，总结本周 3 项核心成果、未完事项与下周重点；\n` +
      `3. 保存完整周报至 workspace/20_Wiki/周报-${today}.md，并写一份 5 行精简版进 outbox/本周周报-${today}.md 汇报给我。`;
    await cb.enqueueWake("alwayson", prompt);
    const ev = pushEvent("个人知识周报", input.detail || `已安排生成截至 ${today} 的效率与知识周报`, "已触发管家");
    return { accepted: true, event: ev };
  }

  if (input.type === "lock_dream") {
    if (!input.force && !cfg.lockDream) {
      const ev = pushEvent("锁屏自动整理", "功能已关闭", "已跳过");
      return { accepted: false, skipped: "disabled", event: ev };
    }
    if (!input.force && tsMs - st.lastLockDreamMs < LOCK_DREAM_COOLDOWN_MS) {
      const ev = pushEvent("锁屏自动整理", "距离上次整理不足 2 小时", "冷却中");
      return { accepted: false, skipped: "cooldown", event: ev };
    }
    const backlog = cb.backlogChars();
    if (!input.force && backlog < LOCK_DREAM_MIN_BACKLOG_CHARS) {
      const ev = pushEvent("锁屏自动整理", "暂无新的对话需要整理", "无需整理");
      return { accepted: false, skipped: "no_backlog", event: ev };
    }
    const res = cb.dreamRun();
    if (res.ok) {
      st.lastLockDreamMs = tsMs;
      const ev = pushEvent("锁屏自动整理", `后台静默整理 ${Math.round(backlog / 100) / 10}K 字新记录`, "整理已启动");
      return { accepted: true, event: ev };
    }
    const ev = pushEvent("锁屏自动整理", res.error || "已有整理任务在运行", "未重复启动");
    return { accepted: false, skipped: res.error || "busy", event: ev };
  }

  if (input.type === "file_landed") {
    const ev = pushEvent(
      input.title || "发现新文件",
      input.detail || "已记录摘要到 00_Inbox（原文件未移动）",
      "已收入收件箱",
    );
    return { accepted: true, event: ev };
  }

  if (input.type === "clipboard_saved") {
    const ev = pushEvent(
      input.title || "剪贴板灵感已收",
      input.detail || "已保存到 00_Inbox 备忘",
      "已自动备忘",
    );
    return { accepted: true, event: ev };
  }

  const ev = pushEvent(
    input.title || "专注免打扰生效",
    input.detail || "检测到全屏状态，通知已暂缓",
    "已静音暂缓",
  );
  return { accepted: true, event: ev };
}
