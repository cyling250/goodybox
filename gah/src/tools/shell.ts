// ============================================================
// 内置工具：shell —— 工作区内命令执行。
// 蓝图写 bash+jobs；Windows 现实=v1 用 ComSpec（cmd /c），GAH_SHELL 可指
// bash；后台 jobs 管理随 M2+（先保证前台命令+超时+输出上限）。围栏口径：
// cwd=工作区根（工具层软围栏，越界命令靠提示词禁令+审批权威兜底——蓝图
// §7.3 如实标注非 OS 级强制）。
// ============================================================

import { execFile, spawn } from "node:child_process";
import path from "node:path";
import { checkShellCommandSafety } from "../approval/commandGuard.ts";
import type { Tool } from "../loop/loop.ts";
import type { ToolSpec } from "../provider/types.ts";

const OUTPUT_CAP = 32 * 1024;
const DEFAULT_TIMEOUT_MS = 60_000;
const MAX_TIMEOUT_MS = 300_000;

/**
 * win32 超时杀进程树（工单批3-5）：child.kill("SIGKILL") 只杀直接子进程，
 * cmd /c 拉起的孙进程（如 node 长睡）泄漏占管道——taskkill /T /F 整树收口
 *（GahModule.cpp shutdownSidecar 先例同款）；失败仅记日志，超时消息照常返回。
 */
function killTreeWin32(pid: number): void {
  execFile("taskkill", ["/PID", String(pid), "/T", "/F"], (err) => {
    if (err) console.error(`gah shell: taskkill 收尾失败（pid ${pid}）：${String(err)}`);
  });
}

/** 解码子进程输出：UTF-8 优先，替换符占比高（GBK 控制台）回退 GBK */
function decodeOutput(buf: Buffer): string {
  const utf8 = buf.toString("utf8");
  const bad = (utf8.match(/\uFFFD/g) ?? []).length;
  if (bad > 0 && bad / Math.max(utf8.length, 1) > 0.05) {
    try {
      return new TextDecoder("gbk").decode(buf);
    } catch {
      return utf8;
    }
  }
  return utf8;
}

export function createShellTool(rootDir: string): Tool {
  const spec: ToolSpec = {
    name: "shell",
    description:
      "在工作区根目录执行 shell 命令（Windows=cmd /c，GAH_SHELL 指定则用它）。" +
      "返回退出码与标准输出/错误（合并，上限 32KB）；默认超时 60s（上限 300s）。",
    parameters: {
      type: "object",
      properties: {
        command: { type: "string", description: "要执行的命令行" },
        timeoutMs: { type: "number", description: "可选，超时毫秒（≤300000）" },
      },
      required: ["command"],
    },
  };

  async function execute(argsText: string): Promise<string> {
    let args: { command?: string; timeoutMs?: number };
    try {
      args = JSON.parse(argsText) as typeof args;
    } catch {
      return "错误：入参不是合法 JSON";
    }
    if (!args.command || !args.command.trim()) return "错误：缺少 command";
    const guard = checkShellCommandSafety(args.command);
    if (!guard.allowed) return guard.reason;
    const timeoutMs = Math.min(
      Math.max(Number(args.timeoutMs) || DEFAULT_TIMEOUT_MS, 1000),
      MAX_TIMEOUT_MS,
    );

    const isWin = process.platform === "win32";
    const shellOverride = process.env.GAH_SHELL;
    // Windows：cmd /d /s /c "<command>" + windowsVerbatimArguments（P-135）。
    // 不能直接 spawn(cmd, ["/c", command])：libuv 会把含空格的 command 参数
    // 整体再包一层引号、并把内部引号转义成 \"——cmd 不认 \"，把
    // \"F:/.../goodybox-cli.exe\" 当命令名报「不是内部或外部命令」（定时三件套
    // 与所有以引号路径开头的命令全数失败）。/s 令 cmd 只剥最外层引号，内部
    // 引号原样执行（AI 按提示词写的 \" JSON 转义照常生效）
    const command = shellOverride
      ? { file: shellOverride, args: ["-c", args.command], verbatim: false }
      : isWin
        ? {
            file: process.env.ComSpec ?? "cmd.exe",
            args: ["/d", "/s", "/c", `"${args.command}"`],
            verbatim: true,
          }
        : { file: "/bin/sh", args: ["-c", args.command], verbatim: false };

    return new Promise<string>((resolve) => {
      const child = spawn(command.file, command.args, {
        cwd: path.resolve(rootDir),
        // stdin 显式断开（工单批3-6）：默认 pipe 且从不关闭，`more` 等读
        // stdin 的命令会干等到超时——ignore（Windows 下空设备）立即 EOF
        stdio: ["ignore", "pipe", "pipe"],
        windowsHide: true,
        windowsVerbatimArguments: command.verbatim,
      });
      const chunks: Buffer[] = [];
      let size = 0;
      let done = false;
      const collect = (c: Buffer) => {
        size += c.length;
        if (size <= OUTPUT_CAP * 2) chunks.push(c); // 硬上限翻倍防失控
      };
      child.stdout.on("data", collect);
      child.stderr.on("data", collect);

      const timer = setTimeout(() => {
        if (done) return;
        done = true;
        // 杀前守卫（R5-04）：直子已退（exitCode/signalCode 任一非 null）即放弃
        // 发杀——直子秒退但孙进程握住 stdio 管道时 close 不来、done 仍 false，
        // 会走到此分支；此刻 child.pid 可能已被系统复用，taskkill /T /F 整树
        // 强杀会误杀无辜进程（C++ 侧同类问题已用 pidIsNode 杀前验名修掉，口径
        // 对齐）。孤孙随句柄释放自行退出，此处仅返回超时文案
        const childExited = child.exitCode !== null || child.signalCode !== null;
        if (!childExited) {
          // win32 走整树收口（孙进程不泄漏），其余平台保持 SIGKILL 原口径
          if (isWin && child.pid) killTreeWin32(child.pid);
          else child.kill("SIGKILL");
        }
        resolve(`错误：命令超时（${timeoutMs}ms）已终止\n${decodeOutput(Buffer.concat(chunks)).slice(0, OUTPUT_CAP)}`);
      }, timeoutMs);

      child.on("error", (err) => {
        if (done) return;
        done = true;
        clearTimeout(timer);
        resolve(`错误：无法启动命令：${String(err)}`);
      });
      child.on("close", (code) => {
        if (done) return;
        done = true;
        clearTimeout(timer);
        const output = decodeOutput(Buffer.concat(chunks));
        const capped =
          output.length > OUTPUT_CAP
            ? output.slice(0, OUTPUT_CAP) + "\n…[已截断]"
            : output;
        resolve(`退出码 ${code ?? "无"}\n${capped}`);
      });
    });
  }

  return { spec, execute };
}
