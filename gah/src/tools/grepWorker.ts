// ============================================================
// grep worker（工单批3-9）：病态回溯正则（如 (a+)+b）在主事件循环同步逐行
// 匹配会冻结整个长驻进程——walk+匹配整体挪 worker_threads，主线程只等结果
// 或超时 terminate（grep.ts 持有 10s 总预算）。
// 实测结论：Node 24 类型剥离对 worker 入口同样生效，.ts 直载可行（无需
// eval 字符串体退路）；本文件无副作用导入安全（parentPort 仅 worker 内非空，
// 主线程 import 常量/类型不触发监听）。
// 协议：入 GrepRequest；出 { hits }（成功）| { error }（坏正则等业务错）。
// ============================================================

import { promises as fs } from "node:fs";
import path from "node:path";
import { parentPort } from "node:worker_threads";

export const MATCH_CAP = 50;
const FILE_CAP = 2000;
const MAX_FILE_BYTES = 1024 * 1024;
const MAX_DEPTH = 8;

export interface GrepHit {
  rel: string;
  line: number;
  text: string;
}

export interface GrepRequest {
  rootAbs: string;
  startRel: string;
  pattern: string;
  glob?: string;
}

export type GrepWorkerResult = { hits: GrepHit[] } | { error: string };

/** 递归收集文本命中（深度/文件数/命中数三重上限，二进制与大文件跳过）——
 *  自 grep.ts 原样搬移（行为不变），仅执行线程换到 worker */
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

// parentPort 仅在 worker 线程非空；主线程 import（常量/类型）走不到这里。
// 局部常量捕获：TS 对回调内的模块级收窄不保持，捕获后即收窄为非空
if (parentPort) {
  const port = parentPort;
  port.on("message", (req: GrepRequest) => {
    let regex: RegExp;
    try {
      regex = new RegExp(req.pattern); // 编译廉价；病态回溯发生在 match 段
    } catch (err) {
      port.postMessage({ error: `pattern 不是合法正则：${String(err)}` } satisfies GrepWorkerResult);
      return;
    }
    const hits: GrepHit[] = [];
    walk(req.rootAbs, req.startRel, regex, req.glob, 0, { files: 0 }, hits)
      .then(() => port.postMessage({ hits } satisfies GrepWorkerResult))
      .catch((err) => port.postMessage({ error: String(err) } satisfies GrepWorkerResult));
  });
}
