// ============================================================
// 内置工具（M0 唯一一件）：fs —— 根目录围栏文件工具。
// read_file / write_file / list_dir 三动作合一；围栏 = GAH 家目录
// （工具层软围栏，蓝图 §7.3：v1 如实标注非 OS 级强制）。M1 再扩
// str_replace/grep/bash+jobs。
// ============================================================

import { promises as fs } from "node:fs";
import path from "node:path";
import type { Tool } from "../loop/loop.ts";
import type { ToolSpec } from "../provider/types.ts";

const READ_CAP_BYTES = 256 * 1024;
const WRITE_CAP_BYTES = 2 * 1024 * 1024; // 写入上限：write_file 内容 / str_replace 目标文件
const LIST_CAP_ENTRIES = 500;

export class FenceError extends Error {
  constructor(message: string) {
    super(message);
    this.name = "FenceError";
  }
}

/** 解出围栏内绝对路径；越界抛 FenceError（Windows 大小写不敏感口径） */
export function resolveWithin(root: string, rel: string): string {
  const rootAbs = path.resolve(root);
  const abs = path.resolve(rootAbs, rel);
  const norm = (p: string) => (process.platform === "win32" ? p.toLowerCase() : p);
  const nAbs = norm(abs);
  const nRoot = norm(rootAbs);
  if (nAbs !== nRoot && !nAbs.startsWith(nRoot + path.sep)) {
    throw new FenceError(`路径越界：${rel}（仅限工作区 ${rootAbs} 内）`);
  }
  return abs;
}

/** 多根版本（T-140）：工作区根之外可附加授权根（如 GoodyBox 数据目录）；
 *  逐根尝试包含关系，全部不包含才抛 FenceError */
export function resolveWithinAny(roots: string[], p: string): string {
  for (const root of roots) {
    const rootAbs = path.resolve(root);
    const abs = path.resolve(rootAbs, p);
    const norm = (x: string) => (process.platform === "win32" ? x.toLowerCase() : x);
    const nAbs = norm(abs);
    const nRoot = norm(rootAbs);
    if (nAbs === nRoot || nAbs.startsWith(nRoot + path.sep)) return abs;
  }
  throw new FenceError(
    `路径越界：${p}（仅限工作区 ${roots.map((r) => path.resolve(r)).join("、")} 内；` +
      `数据目录外的外部操作请先向用户说明并征得同意）`,
  );
}

export function createFsTool(
  rootDir: string,
  opts?: { writeRoots?: string[]; readOnly?: boolean; extraRoots?: string[] },
): Tool {
  const spec: ToolSpec = {
    name: "fs",
    description:
      "工作区文件工具（根目录围栏，路径相对工作区根）。动作：" +
      "read_file 读文本文件（大文件用 start_line/max_lines 分段读取，" +
      "回包首行标注「第 a–b 行 / 共 N 行」）/ write_file 写文本文件（自动建父目录）/ " +
      "list_dir 列目录 / str_replace 精确串替换（old 全部出现处替换为 new）。",
    parameters: {
      type: "object",
      properties: {
        action: {
          type: "string",
          enum: ["read_file", "write_file", "list_dir", "str_replace"],
        },
        path: { type: "string", description: "相对工作区根的路径" },
        start_line: { type: "number", description: "read_file 可选：起始行（1 起）" },
        max_lines: { type: "number", description: "read_file 可选：最多读取行数" },
        content: { type: "string", description: "write_file 的文本内容" },
        old: { type: "string", description: "str_replace 的被替换串" },
        new: { type: "string", description: "str_replace 的替换串" },
      },
      required: ["action", "path"],
    },
  };

  async function execute(argsText: string): Promise<string> {
    let args: {
      action?: string;
      path?: string;
      start_line?: number;
      max_lines?: number;
      content?: string;
      old?: string;
      new?: string;
    };
    try {
      args = JSON.parse(argsText) as typeof args;
    } catch {
      return "错误：入参不是合法 JSON";
    }
    if (!args.action || !args.path) return "错误：缺少 action 或 path";
    let abs: string;
    try {
      // T-140：围栏=工作区根+附加授权根（GoodyBox 数据目录——软件数据文件
      // 可自由读写，运行文件与数据目录之外仍拒）
      abs = resolveWithinAny([rootDir, ...(opts?.extraRoots ?? [])], args.path);
    } catch (err) {
      return `错误：${String(err)}`;
    }
    // 写范围门（批 4 做梦安全围栏）：写动作（write_file/str_replace，含隐式
    // 建目录）限 writeRoots 内；readOnly 模式写动作直接回错误（读范围不变）
    const isWriteAction =
      args.action === "write_file" ||
      args.action === "str_replace";
    if (isWriteAction && (opts?.readOnly || opts?.writeRoots)) {
      if (opts.readOnly) {
        return `错误：当前为只读模式（做梦计划阶段），不能执行 ${args.action}；请只产出修改计划`;
      }
      const roots = (opts.writeRoots ?? []).map((w) => path.resolve(rootDir, w));
      const inside = roots.some((w) => {
        const nAbs = process.platform === "win32" ? abs.toLowerCase() : abs;
        const nRoot = process.platform === "win32" ? w.toLowerCase() : w;
        return nAbs === nRoot || nAbs.startsWith(nRoot + path.sep);
      });
      if (!inside) {
        return `错误：写范围仅限 ${opts.writeRoots!.join("、")} 内（越界拒绝：${args.path}）`;
      }
    }

    switch (args.action) {
      case "read_file": {
        let buf: Buffer;
        try {
          buf = await fs.readFile(abs);
        } catch {
          return `错误：文件不存在或不可读：${args.path}`;
        }
        const truncated = buf.length > READ_CAP_BYTES;
        const text = buf.subarray(0, READ_CAP_BYTES).toString("utf8");
        // 分段读取（T-127 批 1-4）：给了 start_line/max_lines 才走行窗，
        // 首行标注区间与总行数（配合 spill 闸的「分段读取 spill 文件」指引）
        const startRaw = Number(args.start_line);
        const maxRaw = Number(args.max_lines);
        const hasWindow =
          (Number.isFinite(startRaw) && startRaw >= 1) ||
          (Number.isFinite(maxRaw) && maxRaw >= 1);
        if (!hasWindow) {
          return truncated ? `${text}\n…[已截断，原文件 ${buf.length} 字节]` : text;
        }
        const lines = text.split("\n");
        const start = Number.isFinite(startRaw) && startRaw >= 1 ? Math.floor(startRaw) : 1;
        const maxLines = Number.isFinite(maxRaw) && maxRaw >= 1 ? Math.floor(maxRaw) : lines.length;
        const slice = lines.slice(start - 1, start - 1 + maxLines);
        const end = start - 1 + slice.length;
        const head = `第 ${start}–${end} 行 / 共 ${lines.length} 行`;
        const tail = truncated && end >= lines.length ? `\n…[已截断，原文件 ${buf.length} 字节]` : "";
        return `${head}\n${slice.join("\n")}${tail}`;
      }
      case "write_file": {
        const content = typeof args.content === "string" ? args.content : "";
        const bytes = Buffer.byteLength(content, "utf8");
        if (bytes > WRITE_CAP_BYTES) {
          return `错误：写入超限（${bytes} 字节 > 上限 ${WRITE_CAP_BYTES} 字节）；请缩小写入范围或分多次小写入`;
        }
        await fs.mkdir(path.dirname(abs), { recursive: true });
        await fs.writeFile(abs, content, "utf8");
        return `已写入 ${bytes} 字节 → ${args.path}`;
      }
      case "list_dir": {
        let entries: Array<{ isDirectory: () => boolean; name: string }>;
        try {
          entries = await fs.readdir(abs, { withFileTypes: true });
        } catch {
          return `错误：目录不存在或不可读：${args.path}`;
        }
        if (entries.length > LIST_CAP_ENTRIES) {
          entries = entries.slice(0, LIST_CAP_ENTRIES);
        }
        const lines = entries.map((e) => (e.isDirectory() ? "d " : "  ") + e.name);
        return lines.length > 0 ? lines.join("\n") : "（空目录）";
      }
      case "str_replace": {
        const oldStr = typeof args.old === "string" ? args.old : "";
        const newStr = typeof args.new === "string" ? args.new : "";
        if (!oldStr) return "错误：str_replace 需要 old（被替换串）";
        // 目标文件超限先拒（防全文读内存失控，read_file 256KB cap 同思路）；
        // stat 失败=文件不存在/不可读，错误形态与 readFile 分支一致
        let size: number;
        try {
          size = (await fs.stat(abs)).size;
        } catch {
          return `错误：文件不存在或不可读：${args.path}`;
        }
        if (size > WRITE_CAP_BYTES) {
          return `错误：文件超限（${size} 字节 > 上限 ${WRITE_CAP_BYTES} 字节），str_replace 拒绝；请先缩小文件`;
        }
        let before: string;
        try {
          before = await fs.readFile(abs, "utf8");
        } catch {
          return `错误：文件不存在或不可读：${args.path}`;
        }
        const count = before.split(oldStr).length - 1;
        if (count === 0) return `错误：old 未出现在 ${args.path} 中`;
        await fs.writeFile(abs, before.split(oldStr).join(newStr), "utf8");
        return `已替换 ${count} 处 → ${args.path}`;
      }
      default:
        return `错误：未知动作 ${args.action}`;
    }
  }

  return { spec, execute };
}
