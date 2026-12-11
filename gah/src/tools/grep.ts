// ============================================================
// 内置工具：grep —— 工作区正则搜索（纯 TS 实现）。
// 蓝图写 grep(ripgrep)；v1 工作区围栏内文件量小、零新二进制依赖（下载
// 纪律），ripgrep 后置为可选加速（config 挂接点留待实测后再议）。
// 工单批3-9：walk+匹配整体在 worker_threads 执行（见 grepWorker.ts）——
// 病态回溯正则不再冻结主事件循环，超时 terminate 并报错。
// ============================================================

import path from "node:path";
import { Worker } from "node:worker_threads";
import type { Tool } from "../loop/loop.ts";
import { resolveWithinAny } from "./fs.ts";
import { MATCH_CAP, type GrepRequest, type GrepWorkerResult } from "./grepWorker.ts";
import type { ToolSpec } from "../provider/types.ts";

// 命中上限（执行侧常量在 grepWorker.ts，此处仅用于输出标注，单一来源）
// 与 worker 总预算：病态正则最多耗 10s，超时 terminate 后如实报错
const GREP_TIMEOUT_MS = 10_000;
const OUTPUT_CAP = 8 * 1024;

/**
 * worker 单趟执行：起 Worker → 发请求 → 等结果/错误；10s 总预算到点
 * terminate（病态回溯正则的兜底，报告文案「模式过于复杂或匹配超时」）。
 * 每次调用独立 worker（起停 ~几十 ms，grep 调用频度下可忽略），用完即收，
 * 不留常驻线程。
 */
function runGrepWorker(req: GrepRequest): Promise<GrepWorkerResult> {
  return new Promise<GrepWorkerResult>((resolve, reject) => {
    // Node 24 类型剥离对 worker 入口生效（已实测），.ts 直载主路线；
    // 若未来运行时变更致加载失败，worker.on("error") 会以错误文本兜底返回
    const worker = new Worker(new URL("./grepWorker.ts", import.meta.url));
    let settled = false;
    let timer: NodeJS.Timeout | undefined;
    // 重入护栏（工单批C 核对补述）：超时/message/error/异常退出四路只许
    // 先到者结算一次，防二次 resolve/reject 与重复 terminate
    const finish = (fn: () => void): void => {
      if (settled) return;
      settled = true;
      clearTimeout(timer);
      void worker.terminate();
      fn();
    };
    timer = setTimeout(
      () => finish(() => reject(new Error("模式过于复杂或匹配超时（10s 上限）"))),
      GREP_TIMEOUT_MS,
    );
    worker.on("message", (m: GrepWorkerResult) => finish(() => resolve(m)));
    worker.on("error", (err) => finish(() => reject(new Error(String(err)))));
    worker.on("exit", (code) => {
      if (!settled && code !== 0) finish(() => reject(new Error(`grep worker 异常退出（${code}）`)));
    });
    worker.postMessage(req);
  });
}

export function createGrepTool(
  rootDir: string,
  opts?: { extraRoots?: string[] },
): Tool {
  const spec: ToolSpec = {
    name: "grep",
    description:
      "工作区正则搜索（只读）：pattern 为 JavaScript 正则，可选 glob 过滤文件名" +
      "（如 \"*.md\"）、path 限定相对起点。返回 rel:line: 内容行，最多 50 条。",
    parameters: {
      type: "object",
      properties: {
        pattern: { type: "string", description: "JavaScript 正则表达式" },
        glob: { type: "string", description: "可选，文件名过滤（*.md 等）" },
        path: { type: "string", description: "可选，相对起点目录（默认工作区根）" },
      },
      required: ["pattern"],
    },
  };

  async function execute(argsText: string): Promise<string> {
    let args: { pattern?: string; glob?: string; path?: string };
    try {
      args = JSON.parse(argsText) as typeof args;
    } catch {
      return "错误：入参不是合法 JSON";
    }
    if (!args.pattern) return "错误：缺少 pattern";
    // T-140：起点围栏=工作区根+附加授权根（GoodyBox 数据目录）。工作区内
    // 起点维持原语义（rootAbs=工作区根+相对 startRel，结果带子路径前缀）；
    // 起点落在附加根内（如数据目录绝对路径）时搜索根改设为该起点
    let startRel = ".";
    let rootAbs = path.resolve(rootDir);
    if (args.path) {
      try {
        const startAbs = resolveWithinAny(
          [rootDir, ...(opts?.extraRoots ?? [])],
          args.path,
        );
        const nWorkspace = path.resolve(rootDir).toLowerCase();
        const nStart = startAbs.toLowerCase();
        if (nStart === nWorkspace || nStart.startsWith(nWorkspace + path.sep)) {
          startRel = args.path; // 工作区内：原语义不变
        } else {
          rootAbs = startAbs; // 附加根内：搜索根改设为起点（结果相对起点）
          startRel = ".";
        }
      } catch (err) {
        return `错误：${String(err)}`;
      }
    }
    let result: GrepWorkerResult;
    try {
      // 坏正则/异常统一以错误文本回模型自纠；匹配全程不占主线程
      result = await runGrepWorker({
        rootAbs,
        startRel: startRel === "." ? "" : startRel,
        pattern: args.pattern,
        glob: args.glob,
      });
    } catch (err) {
      return `错误：${String(err)}`;
    }
    if ("error" in result) return `错误：${result.error}`;
    const hits = result.hits;
    if (hits.length === 0) return "（无匹配）";
    const body = hits.map((h) => `${h.rel}:${h.line}: ${h.text}`).join("\n");
    const note = hits.length >= MATCH_CAP ? `\n…[已达上限 ${MATCH_CAP} 条]` : "";
    const out = body + note;
    return out.length > OUTPUT_CAP ? out.slice(0, OUTPUT_CAP) + "\n…[已截断]" : out;
  }

  return { spec, execute };
}
