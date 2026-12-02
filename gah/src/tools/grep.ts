// ============================================================
// 内置工具：grep —— 工作区正则搜索（纯 TS 实现）。
// 蓝图写 grep(ripgrep)；v1 工作区围栏内文件量小、零新二进制依赖（下载
// 纪律），ripgrep 后置为可选加速（config 挂接点留待实测后再议）。
// ============================================================

import { promises as fs } from "node:fs";
import path from "node:path";
import type { Tool } from "../loop/loop.ts";
import { resolveWithin } from "./fs.ts";
import type { ToolSpec } from "../provider/types.ts";

const MATCH_CAP = 50;
const FILE_CAP = 2000;
const MAX_FILE_BYTES = 1024 * 1024;
const MAX_DEPTH = 8;
const OUTPUT_CAP = 8 * 1024;

interface GrepHit {
  rel: string;
  line: number;
  text: string;
}

/** 递归收集文本命中（深度/文件数/命中数三重上限，二进制与大文件跳过） */
async function walk(
  rootAbs: string,
  dirRel: string,
  regex: RegExp,
  glob: string | undefined,
  depth: number,
  state: { files: number },
  hits: GrepHit[],
): Promise<void> {
  if (depth > MAX_DEPTH || hits.length >= MATCH_CAP || state.files > FILE_CAP) return;
  const abs = path.resolve(rootAbs, dirRel);
  let entries: Array<{ isDirectory: () => boolean; name: string }>;
  try {
    entries = await fs.readdir(abs, { withFileTypes: true });
  } catch {
    return;
  }
  for (const e of entries) {
    if (hits.length >= MATCH_CAP || state.files > FILE_CAP) return;
    const rel = dirRel ? `${dirRel}/${e.name}` : e.name;
    if (e.isDirectory()) {
      await walk(rootAbs, rel, regex, glob, depth + 1, state, hits);
      continue;
    }
    if (glob && !globMatches(glob, e.name)) continue;
    state.files++;
    const absFile = path.resolve(rootAbs, rel);
    let buf: Buffer;
    try {
      const st = await fs.stat(absFile);
      if (st.size > MAX_FILE_BYTES || st.size === 0) continue;
      buf = await fs.readFile(absFile);
    } catch {
      continue;
    }
    if (buf.subarray(0, 8192).includes(0)) continue; // 二进制启发：头部含 NUL
    const text = buf.toString("utf8");
    const lines = text.split("\n");
    for (let i = 0; i < lines.length && hits.length < MATCH_CAP; i++) {
      if (regex.test(lines[i])) {
        hits.push({ rel, line: i + 1, text: lines[i].trim().slice(0, 200) });
      }
    }
  }
}

/** 极简 glob：仅支持 *.ext / *name* 形态（模型常用面），其余全不匹配 */
function globMatches(glob: string, name: string): boolean {
  if (glob.startsWith("*.")) return name.toLowerCase().endsWith(glob.slice(1).toLowerCase());
  if (glob.startsWith("*") && glob.endsWith("*")) {
    return name.toLowerCase().includes(glob.slice(1, -1).toLowerCase());
  }
  return name === glob;
}

export function createGrepTool(rootDir: string): Tool {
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
    let regex: RegExp;
    try {
      regex = new RegExp(args.pattern);
    } catch (err) {
      return `错误：pattern 不是合法正则：${String(err)}`;
    }
    let startRel = ".";
    if (args.path) {
      try {
        resolveWithin(rootDir, args.path); // 围栏校验（起点越界即拒）
        startRel = args.path;
      } catch (err) {
        return `错误：${String(err)}`;
      }
    }
    const rootAbs = path.resolve(rootDir);
    const hits: GrepHit[] = [];
    await walk(rootAbs, startRel === "." ? "" : startRel, regex, args.glob, 0, { files: 0 }, hits);
    if (hits.length === 0) return "（无匹配）";
    const body = hits.map((h) => `${h.rel}:${h.line}: ${h.text}`).join("\n");
    const note = hits.length >= MATCH_CAP ? `\n…[已达上限 ${MATCH_CAP} 条]` : "";
    const out = body + note;
    return out.length > OUTPUT_CAP ? out.slice(0, OUTPUT_CAP) + "\n…[已截断]" : out;
  }

  return { spec, execute };
}
