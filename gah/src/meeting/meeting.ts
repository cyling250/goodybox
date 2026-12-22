// ============================================================
// meeting/meeting.ts：本地离线会议/网课纪要引擎。
//
// 架构对齐 RapidOCR（纯本地子进程，零音频上传隐私保护）：
// 1. 通过 meetings/recorder-cmd.json 驱动桌面宿主原生 WASAPI Loopback 录屏声，
//    输出 16kHz 单声道 PCM WAV 到 <gahHome>/meetings/；
// 2. 自动探测本机 whisper.cpp 可执行文件（whisper-cli.exe / main.exe）与 GGML
//    模型（*.bin），有即一键离线转写；尚未下载模型时也支持直接粘贴/导入
//    .srt / .vtt / .txt 字幕或会议记录一键生成结构化纪要并写入日历待办。
// ============================================================

import { execFile } from "node:child_process";
import { existsSync, mkdirSync, readdirSync, readFileSync, renameSync, statSync, writeFileSync } from "node:fs";
import path from "node:path";

export interface WhisperDetection {
  available: boolean;
  exePath: string;
  modelPath: string;
  whisperDir: string;
}

export interface MeetingRecordingEntry {
  name: string;
  bytes: number;
  mtimeMs: number;
  hasTranscript: boolean;
}

export function meetingsDir(home: string): string {
  const dir = path.join(home, "meetings");
  mkdirSync(dir, { recursive: true });
  return dir;
}

export function whisperDirOf(home: string): string {
  const dir = path.join(home, "whisper");
  mkdirSync(dir, { recursive: true });
  return dir;
}

export function detectWhisperEngine(home: string): WhisperDetection {
  const wDir = whisperDirOf(home);
  const candidatesDir = [
    wDir,
    path.join(path.dirname(home), "whisper"),
    path.join(process.cwd(), "tools", "whisper"),
  ];
  const exeNames = ["whisper-cli.exe", "main.exe", "whisper.exe", "whisper-cli", "whisper"];

  let exePath = "";
  let modelPath = "";
  for (const d of candidatesDir) {
    if (!existsSync(d)) continue;
    if (!exePath) {
      for (const n of exeNames) {
        const p = path.join(d, n);
        if (existsSync(p)) {
          exePath = p;
          break;
        }
      }
    }
    if (!modelPath) {
      try {
        const bins = readdirSync(d).filter((f) => f.toLowerCase().endsWith(".bin"));
        if (bins.length > 0) modelPath = path.join(d, bins[0]);
      } catch {
        // 忽略目录不可读
      }
    }
  }
  return {
    available: Boolean(exePath && modelPath),
    exePath,
    modelPath,
    whisperDir: wDir,
  };
}

export function listMeetingRecordings(home: string): MeetingRecordingEntry[] {
  const dir = meetingsDir(home);
  const items: MeetingRecordingEntry[] = [];
  let files: string[] = [];
  try {
    files = readdirSync(dir);
  } catch {
    return items;
  }
  for (const name of files) {
    if (!name.toLowerCase().endsWith(".wav")) continue;
    const full = path.join(dir, name);
    try {
      const st = statSync(full);
      if (!st.isFile()) continue;
      const txtPath = full.replace(/\.wav$/i, ".txt");
      items.push({
        name,
        bytes: st.size,
        mtimeMs: Math.round(st.mtimeMs),
        hasTranscript: existsSync(txtPath),
      });
    } catch {
      // 忽略并发移除
    }
  }
  items.sort((a, b) => b.mtimeMs - a.mtimeMs);
  return items.slice(0, 20);
}

export function readRecorderState(home: string): {
  recording: boolean;
  file: string;
  startedAtMs: number;
  error: string;
} {
  const file = path.join(meetingsDir(home), "recorder-state.json");
  if (!existsSync(file)) return { recording: false, file: "", startedAtMs: 0, error: "" };
  try {
    const raw = JSON.parse(readFileSync(file, "utf8")) as Record<string, unknown>;
    return {
      recording: raw.recording === true,
      file: typeof raw.file === "string" ? raw.file : "",
      startedAtMs: typeof raw.startedAtMs === "number" ? raw.startedAtMs : 0,
      error: typeof raw.error === "string" ? raw.error : "",
    };
  } catch {
    return { recording: false, file: "", startedAtMs: 0, error: "" };
  }
}

export function sendRecorderCommand(home: string, action: "start" | "stop"): { ok: true; action: "start" | "stop" } {
  const dir = meetingsDir(home);
  const target = path.join(dir, "recorder-cmd.json");
  const tmp = `${target}.tmp.${process.pid}.${Date.now()}`;
  writeFileSync(tmp, JSON.stringify({ action, tsMs: Date.now() }, null, 2) + "\n", "utf8");
  renameSync(tmp, target);
  return { ok: true, action };
}

export function cleanSubtitleTranscript(raw: string): string {
  return raw
    .replace(/^WEBVTT\s*/i, "")
    .replace(/^\d+\s*$/gm, "")
    .replace(/\d{2}:\d{2}:\d{2}[.,]\d{3}\s*-->\s*\d{2}:\d{2}:\d{2}[.,]\d{3}.*$/gm, "")
    .replace(/\r/g, "")
    .replace(/\n{3,}/g, "\n\n")
    .trim();
}

export async function transcribeMeetingWavOffline(
  home: string,
  fileName: string,
): Promise<{ ok: boolean; transcript?: string; error?: string }> {
  if (!fileName || /[\\/]|^\.\.?$/.test(fileName) || !fileName.toLowerCase().endsWith(".wav")) {
    return { ok: false, error: "录音文件名非法" };
  }
  const wavPath = path.join(meetingsDir(home), fileName);
  if (!existsSync(wavPath)) return { ok: false, error: "未找到该录音文件" };

  const detected = detectWhisperEngine(home);
  if (!detected.available) {
    return {
      ok: false,
      error:
        `尚未安装本地离线转写引擎（whisper.cpp）。请将 whisper-cli.exe 与 ggml 模型（如 ggml-small.bin）` +
        `放入 ${detected.whisperDir}，或直接把会议字幕/记录粘贴到下方一键生成纪要。`,
    };
  }

  const outPrefix = wavPath.replace(/\.wav$/i, "");
  return new Promise((resolve) => {
    execFile(
      detected.exePath,
      ["-m", detected.modelPath, "-f", wavPath, "-l", "zh", "-nt", "-otxt", "-of", outPrefix],
      { timeout: 10 * 60_000, windowsHide: true },
      (err, stdout, stderr) => {
        if (err) {
          resolve({ ok: false, error: `离线转写失败：${String(stderr || err.message).slice(0, 260)}` });
          return;
        }
        const txtFile = `${outPrefix}.txt`;
        const text = existsSync(txtFile) ? readFileSync(txtFile, "utf8").trim() : String(stdout).trim();
        resolve({ ok: true, transcript: text });
      },
    );
  });
}

export async function triggerMeetingSummary(
  title: string,
  rawTranscript: string,
  enqueueWake: (source: string, text: string) => Promise<{ id: string }>,
): Promise<{ ok: boolean; runId?: string; error?: string }> {
  const cleaned = cleanSubtitleTranscript(rawTranscript);
  if (!cleaned) return { ok: false, error: "会议转录或字幕内容为空" };
  const today = new Date().toISOString().slice(0, 10);
  const safeTitle = (title || "会议纪要").replace(/[\\/:*?"<>|\r\n]/g, " ").trim().slice(0, 32) || "会议纪要";
  const prompt =
    `请帮我整理这份「${safeTitle}」（${today}）的会议/网课记录：\n\n` +
    `\`\`\`\n${cleaned.slice(0, 14_000)}\n\`\`\`\n\n` +
    `请完成以下 3 件事：\n` +
    `1. 提炼【核心结论】【关键决策】【待办事项（Action Items）】并保存完整纪要至 workspace/10_Projects/${today}_${safeTitle}.md；\n` +
    `2. 如果里面有明确需要我跟进的待办与时间节点，使用 goodybox-cli todo_add 帮我写入桌面日历待办（标题≤10字，细节写进 desc）；\n` +
    `3. 把 5 行精华总结写入 outbox/会议纪要-${safeTitle}.md 弹窗通知我。`;
  const enq = await enqueueWake("manual", prompt);
  return { ok: true, runId: enq.id };
}
