// ============================================================
// memory/workspace.ts：面向个人日常使用的「防乱 4 文件夹工作区」与
// 「防退化透明记忆治理引擎」（吸收 OpenViking L0/L1/L2 渐进导览、
// Karpathy LLM Wiki 防乱目录法、透明纠偏台与快照回滚护栏）。
//
// 设计原则：
// 1. 零外部依赖、100% 纯本地 Markdown 真相源（Obsidian/任意编辑器直开）；
// 2. 自动建好 4 个防乱目录（00_Inbox / 10_Projects / 20_Wiki / 99_Archive）与 RULES.md，
//    绝不覆盖已有文件；
// 3. 任何记忆写/归档/回滚操作前先落 dream/snapshots/ 快照，永不误删丢数据；
// 4. 所有路径严格经白名单与路径穿越防线校验（拒绝 .. / 绝对路径 / 保留设备名）。
// ============================================================

import {
  cpSync,
  type Dirent,
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  statSync,
  writeFileSync,
} from "node:fs";
import path from "node:path";
import { DatabaseSync } from "node:sqlite";
import { snapshotMemory, listSnapshots } from "../dream/dream.ts";
import { safeName } from "../gateway/server.ts";

export const WORKSPACE_FOLDERS = [
  { id: "00_Inbox", label: "00_Inbox · 收件箱", desc: "临时草稿、AI 刚产出的文件、待整理资料" },
  { id: "10_Projects", label: "10_Projects · 项目", desc: "进行中的任务与专题文档" },
  { id: "20_Wiki", label: "20_Wiki · 知识库", desc: "沉淀复用笔记、方法论与结论" },
  { id: "99_Archive", label: "99_Archive · 归档", desc: "已完成或过时资料（不删历史也不污染检索）" },
] as const;

export type WorkspaceFolderId = (typeof WORKSPACE_FOLDERS)[number]["id"];

const VALID_FOLDERS = new Set<string>(WORKSPACE_FOLDERS.map((f) => f.id));
const MAX_NOTE_BYTES = 128 * 1024; // 单文件编辑上限 128KB
const RULES_SEED = `# RULES.md —— 个人 AI 工作区整理规矩

> 本文件由 GoodyBox 自动创建（可随时修改），用于约束管家整理你的个人文件。

## 4 文件夹防乱分工
1. \`00_Inbox/\`（收件箱）：临时草稿、会议记录、AI 新生成的文档一律先放这里，不散落根目录。
2. \`10_Projects/\`（进行中项目）：正在推进的任务文档，命名建议 \`YYYY-MM-DD_主题.md\`。
3. \`20_Wiki/\`（沉淀知识库）：提炼后的长期知识、复用模板、工具手册。
4. \`99_Archive/\`（归档冷库）：已完成或过时的旧版本移入这里保留，不做破坏性删除。

## 整理原则
- 重命名与归档前保留原出处与日期；
- 合并重复草稿时保留关键事实与最新结论；
- 发现稳定个人偏好时，同步写入 \`memory/MEMORY.md\` 的「长期铁律」。
`;

/** 仅缺才建 4 文件夹个人防乱工作区与 RULES.md（幂等，永不覆盖用户已有文件） */
export function ensurePersonalWorkspace(home: string): string {
  const root = path.join(home, "workspace");
  mkdirSync(root, { recursive: true });
  for (const f of WORKSPACE_FOLDERS) {
    mkdirSync(path.join(root, f.id), { recursive: true });
  }
  const rulesPath = path.join(root, "RULES.md");
  if (!existsSync(rulesPath)) {
    writeFileSync(rulesPath, RULES_SEED, "utf8");
  }
  return root;
}

/** 提取 L0 一句话摘要（首条有效标题或正文，≤76 字，纯确定性零 Token 成本） */
export function extractL0Summary(content: string): string {
  for (const rawLine of content.split(/\r?\n/)) {
    const line = rawLine.trim();
    if (!line || line === "---" || line.startsWith("<!--")) continue;
    const cleaned = line.replace(/^#+\s*/, "").replace(/^>\s*/, "").replace(/^[-*]\s+/, "").trim();
    if (!cleaned) continue;
    return cleaned.length > 76 ? cleaned.slice(0, 75) + "…" : cleaned;
  }
  return "（空文档）";
}

export interface WorkspaceFileEntry {
  folder: WorkspaceFolderId;
  name: string;
  bytes: number;
  mtimeMs: number;
  summary: string;
}

/** 列出个人工作区 4 个文件夹的文件清单（附 L0 一句话摘要，按最近修改倒序） */
export function listWorkspaceFiles(home: string): {
  root: string;
  folders: Array<{ id: WorkspaceFolderId; label: string; desc: string; count: number }>;
  files: WorkspaceFileEntry[];
} {
  const root = ensurePersonalWorkspace(home);
  const files: WorkspaceFileEntry[] = [];
  const counts = new Map<WorkspaceFolderId, number>();
  for (const f of WORKSPACE_FOLDERS) counts.set(f.id, 0);

  for (const f of WORKSPACE_FOLDERS) {
    const dir = path.join(root, f.id);
    let entries: Dirent[] = [];
    try {
      entries = readdirSync(dir, { withFileTypes: true });
    } catch {
      continue;
    }
    for (const e of entries) {
      if (!e.isFile()) continue;
      const full = path.join(dir, String(e.name));
      try {
        const st = statSync(full);
        let summary = "";
        if (st.size <= 256 * 1024 && /\.(md|txt|json|yml|yaml|csv|log)$/i.test(String(e.name))) {
          summary = extractL0Summary(readFileSync(full, "utf8").slice(0, 2048));
        } else {
          summary = `${path.extname(String(e.name)).toUpperCase() || "文件"}`;
        }
        files.push({
          folder: f.id,
          name: String(e.name),
          bytes: st.size,
          mtimeMs: Math.round(st.mtimeMs),
          summary,
        });
        counts.set(f.id, (counts.get(f.id) ?? 0) + 1);
      } catch {
        // 忽略并发移除文件
      }
    }
  }
  files.sort((a, b) => b.mtimeMs - a.mtimeMs);
  return {
    root,
    folders: WORKSPACE_FOLDERS.map((f) => ({
      id: f.id,
      label: f.label,
      desc: f.desc,
      count: counts.get(f.id) ?? 0,
    })),
    files,
  };
}

/** 构造紧凑 L0 个人工作区导览（注入系统提示词，≤1.5KB，零 Token 浪费） */
export function buildWorkspaceL0PromptSection(home: string): string {
  const { files } = listWorkspaceFiles(home);
  // 归档冷库不注入默认 L0，防旧资料噪声污染日常对话
  const active = files.filter((f) => f.folder !== "99_Archive").slice(0, 18);
  if (active.length === 0) return "";
  const lines = active.map((f) => `- workspace/${f.folder}/${f.name}：${f.summary}`);
  return (
    "# 个人工作区 L0 导览（workspace/，按需用 fs/grep 下钻读全文）\n\n" +
    "新建草稿请默认落 `workspace/00_Inbox/`，项目文档落 `workspace/10_Projects/`，沉淀知识落 `workspace/20_Wiki/`。\n" +
    lines.join("\n")
  );
}

function resolveWorkspaceFile(home: string, folder: string, name: string): string | null {
  if (!VALID_FOLDERS.has(folder)) return null;
  const clean = safeName(name);
  if (!clean) return null;
  const root = ensurePersonalWorkspace(home);
  const full = path.join(root, folder, clean);
  if (!full.startsWith(path.join(root, folder) + path.sep)) return null;
  return full;
}

export function readWorkspaceNote(home: string, folder: string, name: string): { ok: boolean; content: string; error?: string } {
  const full = resolveWorkspaceFile(home, folder, name);
  if (!full) return { ok: false, content: "", error: "目录或文件名不合法" };
  try {
    const raw = readFileSync(full, "utf8");
    return { ok: true, content: raw.length > MAX_NOTE_BYTES ? raw.slice(0, MAX_NOTE_BYTES) + "\n…[已截断]" : raw };
  } catch {
    return { ok: false, content: "", error: "文件不存在或无法读取" };
  }
}

export function saveWorkspaceNote(
  home: string,
  folder: string,
  name: string,
  content: string,
): { ok: boolean; bytes?: number; name?: string; error?: string } {
  if (!VALID_FOLDERS.has(folder)) return { ok: false, error: "目标目录不合法" };
  const rawName = name.trim().endsWith(".md") || name.includes(".") ? name.trim() : `${name.trim()}.md`;
  const clean = safeName(rawName);
  if (!clean) return { ok: false, error: "文件名不合法（禁止路径分隔符与保留名）" };
  const bytes = Buffer.byteLength(content, "utf8");
  if (bytes > MAX_NOTE_BYTES) return { ok: false, error: "文件超过 128KB 上限" };
  const root = ensurePersonalWorkspace(home);
  const full = path.join(root, folder, clean);
  try {
    writeFileSync(full, content, "utf8");
    return { ok: true, bytes, name: clean };
  } catch (e) {
    return { ok: false, error: String(e) };
  }
}

/** 文件夹间安全移动（自动重名避让 name-2.md，永不静默覆盖丢失文件） */
export function moveWorkspaceNote(
  home: string,
  fromFolder: string,
  name: string,
  toFolder: string,
): { ok: boolean; newName?: string; error?: string } {
  if (fromFolder === toFolder) return { ok: true, newName: name };
  const src = resolveWorkspaceFile(home, fromFolder, name);
  if (!src || !existsSync(src)) return { ok: false, error: "源文件不存在" };
  if (!VALID_FOLDERS.has(toFolder)) return { ok: false, error: "目标目录不合法" };
  const root = ensurePersonalWorkspace(home);
  const clean = safeName(name)!;
  const ext = path.extname(clean);
  const stem = ext ? clean.slice(0, -ext.length) : clean;
  let candidate = clean;
  let seq = 2;
  while (existsSync(path.join(root, toFolder, candidate))) {
    candidate = `${stem}-${seq}${ext}`;
    seq++;
  }
  try {
    renameSync(src, path.join(root, toFolder, candidate));
    return { ok: true, newName: candidate };
  } catch (e) {
    return { ok: false, error: String(e) };
  }
}

// ---- 防退化透明记忆治理（查看/编辑/置顶铁律/安全归档/快照回滚）----

function resolveMemoryFile(home: string, name: string): string | null {
  const clean = safeName(name);
  if (!clean) return null;
  const dir = path.join(home, "memory");
  mkdirSync(dir, { recursive: true });
  return path.join(dir, clean);
}

export function readMemoryNote(home: string, name: string): { ok: boolean; content: string; error?: string } {
  const full = resolveMemoryFile(home, name);
  if (!full) return { ok: false, content: "", error: "文件名不合法" };
  try {
    return { ok: true, content: readFileSync(full, "utf8") };
  } catch {
    return { ok: false, content: "", error: "记忆文件不存在" };
  }
}

export function saveMemoryNote(
  home: string,
  name: string,
  content: string,
): { ok: boolean; bytes?: number; snapshot?: string | null; error?: string } {
  const full = resolveMemoryFile(home, name);
  if (!full) return { ok: false, error: "文件名不合法" };
  const bytes = Buffer.byteLength(content, "utf8");
  if (bytes > MAX_NOTE_BYTES) return { ok: false, error: "记忆文件超过 128KB 上限" };
  // 防退化铁律：写记忆前自动快照 memory/，任何失误一键可回滚
  const snap = snapshotMemory(home, Date.now());
  try {
    writeFileSync(full, content, "utf8");
    return { ok: true, bytes, snapshot: snap };
  } catch (e) {
    return { ok: false, error: String(e) };
  }
}

/** 一键「置顶为长期铁律」：带日期写入 memory/MEMORY.md 的「## 长期铁律（置顶）」段 */
export function pinMemoryRule(home: string, rule: string): { ok: boolean; snapshot?: string | null; error?: string } {
  const trimmed = rule.trim().replace(/\r?\n/g, " ");
  if (!trimmed || trimmed.length > 500) {
    return { ok: false, error: "铁律内容不能为空且不超过 500 字" };
  }
  const dir = path.join(home, "memory");
  mkdirSync(dir, { recursive: true });
  const file = path.join(dir, "MEMORY.md");
  const snap = snapshotMemory(home, Date.now());
  const now = new Date();
  const pad = (n: number) => String(n).padStart(2, "0");
  const dateStr = `${now.getFullYear()}-${pad(now.getMonth() + 1)}-${pad(now.getDate())}`;
  const bullet = `- [${dateStr}] ${trimmed}`;
  const heading = "## 长期铁律（置顶）";

  let text = existsSync(file) ? readFileSync(file, "utf8") : "# MEMORY.md —— 管家主档\n";
  const idx = text.indexOf(heading);
  if (idx >= 0) {
    const afterHead = idx + heading.length;
    text = text.slice(0, afterHead) + "\n" + bullet + text.slice(afterHead);
  } else {
    // 插到首个二级标题之前或文件顶部之后，确保稳居前 200 行自动注入区间
    const firstH2 = text.indexOf("\n## ");
    if (firstH2 >= 0) {
      text = text.slice(0, firstH2) + `\n\n${heading}\n${bullet}\n` + text.slice(firstH2 + 1);
    } else {
      text = text.trimEnd() + `\n\n${heading}\n${bullet}\n`;
    }
  }
  writeFileSync(file, text, "utf8");
  return { ok: true, snapshot: snap };
}

/** 安全归档记忆文件：移入 memory/archive/（保留不可变历史，防止退化遗忘） */
export function archiveMemoryNote(home: string, name: string): { ok: boolean; archivedAs?: string; error?: string } {
  const clean = safeName(name);
  if (!clean || clean.toLowerCase() === "memory.md") {
    return { ok: false, error: "主档 MEMORY.md 不可直接归档，仅支持归档主题记忆文件" };
  }
  const src = path.join(home, "memory", clean);
  if (!existsSync(src)) return { ok: false, error: "记忆文件不存在" };
  snapshotMemory(home, Date.now());
  const archiveDir = path.join(home, "memory", "archive");
  mkdirSync(archiveDir, { recursive: true });
  const now = new Date();
  const pad = (n: number) => String(n).padStart(2, "0");
  const stamp = `${now.getFullYear()}${pad(now.getMonth() + 1)}${pad(now.getDate())}`;
  const destName = `${stamp}_${clean}`;
  renameSync(src, path.join(archiveDir, destName));
  return { ok: true, archivedAs: destName };
}

/** 列出可用快照与一键回滚 memory/（回滚前自动备份当前状态，回滚本身也可逆） */
export function listMemorySnapshots(home: string): string[] {
  return listSnapshots(home).reverse(); // 最新在前
}

export function rollbackMemorySnapshot(home: string, stamp: string): { ok: boolean; backup?: string | null; error?: string } {
  const clean = safeName(stamp);
  if (!clean) return { ok: false, error: "快照名非法" };
  const snapDir = path.join(home, "dream", "snapshots", clean);
  if (!existsSync(snapDir)) return { ok: false, error: "指定快照不存在" };
  const backup = snapshotMemory(home, Date.now());
  const memDir = path.join(home, "memory");
  rmSync(memDir, { recursive: true, force: true });
  cpSync(snapDir, memDir, { recursive: true });
  return { ok: true, backup };
}

// ---- 本地混合关键词极速检索（跨 memory/ + workspace/，零外部服务 <10ms）----

export interface SearchHit {
  scope: "memory" | "workspace";
  folder: string;
  name: string;
  score: number;
  line: number;
  snippet: string;
}

export function searchPersonalKnowledge(home: string, query: string, limit = 20): SearchHit[] {
  const raw = query.trim().toLowerCase();
  if (!raw) return [];
  const terms = raw.split(/\s+/).filter(Boolean);
  const hits: SearchHit[] = [];

  const scanFile = (scope: "memory" | "workspace", folder: string, name: string, full: string) => {
    let text: string;
    try {
      const st = statSync(full);
      if (!st.isFile() || st.size > 256 * 1024) return;
      text = readFileSync(full, "utf8");
    } catch {
      return;
    }
    const lowerName = name.toLowerCase();
    const lines = text.split(/\r?\n/);
    let score = 0;
    let bestLine = 1;
    let bestLineScore = 0;
    let matchedTerms = 0;

    for (const t of terms) {
      let termHit = false;
      if (lowerName.includes(t)) {
        score += 6;
        termHit = true;
      }
      for (let i = 0; i < lines.length; i++) {
        const ll = lines[i].toLowerCase();
        if (ll.includes(t)) {
          score += 2;
          termHit = true;
          const lineHits = terms.filter((k) => ll.includes(k)).length;
          if (lineHits > bestLineScore) {
            bestLineScore = lineHits;
            bestLine = i + 1;
          }
        }
      }
      if (termHit) matchedTerms++;
    }
    if (score === 0) return;
    if (matchedTerms === terms.length && terms.length > 1) score += 4;
    if (folder === "99_Archive" || folder === "archive") score *= 0.6; // 冷库轻微降权

    const primarySnippet = (lines[bestLine - 1] ?? "").trim();
    const missingTerm = terms.find((t) => !primarySnippet.toLowerCase().includes(t));
    const secondaryLine = missingTerm
      ? (lines.find((l) => l.toLowerCase().includes(missingTerm)) ?? "").trim()
      : "";
    const combined = secondaryLine && secondaryLine !== primarySnippet
      ? `${primarySnippet} · ${secondaryLine}`
      : primarySnippet;
    const snippet = combined.slice(0, 120) || extractL0Summary(text);
    hits.push({ scope, folder, name, score, line: bestLine, snippet });
  };

  // 1. 扫描 memory/（含 archive）
  const memDir = path.join(home, "memory");
  if (existsSync(memDir)) {
    for (const e of readdirSync(memDir, { withFileTypes: true })) {
      if (e.isFile()) scanFile("memory", "memory", e.name, path.join(memDir, e.name));
    }
  }
  // 2. 扫描 workspace/ 4 文件夹
  const wsRoot = ensurePersonalWorkspace(home);
  for (const f of WORKSPACE_FOLDERS) {
    const dir = path.join(wsRoot, f.id);
    if (!existsSync(dir)) continue;
    for (const e of readdirSync(dir, { withFileTypes: true })) {
      if (e.isFile()) scanFile("workspace", f.id, e.name, path.join(dir, e.name));
    }
  }

  hits.sort((a, b) => b.score - a.score);

  // 3. 混合 SQLite FTS5 BM25 加权（Node 24 内置 node:sqlite，零外部依赖，提升英文词干与长文档精准度）
  try {
    const ftsDb = new DatabaseSync(":memory:");
    ftsDb.exec("CREATE VIRTUAL TABLE docs USING fts5(key UNINDEXED, title, body, tokenize='unicode61');");
    const ins = ftsDb.prepare("INSERT INTO docs (key, title, body) VALUES (?, ?, ?)");
    const hitMap = new Map<string, SearchHit>();
    for (const h of hits) {
      const key = `${h.scope}:${h.folder}:${h.name}`;
      hitMap.set(key, h);
      const full =
        h.scope === "memory"
          ? path.join(memDir, h.name)
          : path.join(wsRoot, h.folder, h.name);
      try {
        ins.run(key, h.name, readFileSync(full, "utf8").slice(0, 64_000));
      } catch {
        // 忽略并发移除
      }
    }
    const ftsQuery = terms
      .map((t) => `"${t.replace(/"/g, "")}"`)
      .filter((t) => t.length > 2)
      .join(" OR ");
    if (ftsQuery) {
      const rows = ftsDb
        .prepare("SELECT key, bm25(docs) AS rank FROM docs WHERE docs MATCH ? ORDER BY rank LIMIT ?")
        .all(ftsQuery, Math.min(limit * 2, 100)) as Array<{ key: string; rank: number }>;
      for (const r of rows) {
        const hit = hitMap.get(r.key);
        if (hit) hit.score += Math.min(2.5, Math.max(0.5, 2.5 / (1 + Math.abs(r.rank))));
      }
    }
    ftsDb.close();
  } catch {
    // 任意 FTS5 语法边界退回纯加权评分
  }

  hits.sort((a, b) => b.score - a.score);
  return hits.slice(0, Math.max(1, Math.min(limit, 50)));
}

/** 扫描个人工作区积压与静置超 7 天的进行中项目（用于早起晨报与主动唤醒） */
export function inspectPersonalBacklog(
  home: string,
  nowMs = Date.now(),
  staleDays = 7,
): { inboxCount: number; staleProjects: Array<{ name: string; idleDays: number }> } {
  const ws = listWorkspaceFiles(home);
  const inboxCount = ws.folders.find((f) => f.id === "00_Inbox")?.count ?? 0;
  const staleProjects: Array<{ name: string; idleDays: number }> = [];
  for (const f of ws.files) {
    if (f.folder !== "10_Projects") continue;
    const idleDays = Math.floor((nowMs - f.mtimeMs) / (24 * 3600_000));
    if (idleDays >= staleDays) {
      staleProjects.push({ name: f.name, idleDays });
    }
  }
  staleProjects.sort((a, b) => b.idleDays - a.idleDays);
  return { inboxCount, staleProjects };
}

function stripHtmlToMarkdown(html: string): { title: string; text: string } {
  const titleMatch = html.match(/<title[^>]*>([\s\S]*?)<\/title>/i);
  const title = (titleMatch?.[1] ?? "").replace(/\s+/g, " ").trim();
  const cleaned = html
    .replace(/<script[\s\S]*?<\/script>/gi, " ")
    .replace(/<style[\s\S]*?<\/style>/gi, " ")
    .replace(/<noscript[\s\S]*?<\/noscript>/gi, " ")
    .replace(/<\/(p|div|h1|h2|h3|h4|li|tr|br)\s*>/gi, "\n")
    .replace(/<[^>]+>/g, " ")
    .replace(/&nbsp;/gi, " ")
    .replace(/&amp;/gi, "&")
    .replace(/&lt;/gi, "<")
    .replace(/&gt;/gi, ">")
    .replace(/&quot;/gi, '"')
    .replace(/[ \t]+\n/g, "\n")
    .replace(/\n{3,}/g, "\n\n")
    .trim();
  return { title, text: cleaned.slice(0, 24_000) };
}

/** 一键剪藏网页链接或粘贴正文进个人工作区（自动抽正文与 L0 摘要，绝不覆盖旧档） */
export async function clipToWorkspace(
  home: string,
  input: { title?: string; url?: string; content?: string; folder?: string },
): Promise<{ ok: boolean; folder?: WorkspaceFolderId; name?: string; summary?: string; error?: string }> {
  const folder: WorkspaceFolderId = WORKSPACE_FOLDERS.some((f) => f.id === input.folder)
    ? (input.folder as WorkspaceFolderId)
    : input.url?.trim()
      ? "20_Wiki"
      : "00_Inbox";
  let title = (input.title ?? "").trim();
  let body = (input.content ?? "").trim();
  const url = (input.url ?? "").trim();

  if (url && !body) {
    if (!/^https?:\/\/.+/i.test(url)) {
      return { ok: false, error: "链接须以 http:// 或 https:// 开头" };
    }
    try {
      const resp = await fetch(url, {
        headers: { "user-agent": "GoodyBox-Clipper/1.0" },
        signal: AbortSignal.timeout(8000),
      });
      if (!resp.ok) return { ok: false, error: `抓取网页失败（HTTP ${resp.status}）` };
      const raw = (await resp.text()).slice(0, 512 * 1024);
      const parsed = stripHtmlToMarkdown(raw);
      if (!title && parsed.title) title = parsed.title;
      body = parsed.text;
    } catch (err) {
      return { ok: false, error: `无法访问该链接：${String(err).slice(0, 140)}` };
    }
  }

  if (!body && !title) {
    return { ok: false, error: "请填写网页链接或要收藏的文字内容" };
  }

  const today = new Date().toISOString().slice(0, 10);
  const safeBase = (title || body.split(/\r?\n/)[0] || "随手剪藏")
    .replace(/[\\/:*?"<>|\r\n]/g, " ")
    .replace(/\s+/g, "-")
    .slice(0, 36)
    .replace(/^-+|-+$/g, "") || "剪藏笔记";

  const root = ensurePersonalWorkspace(home);
  let candidate = `${today}_${safeBase}.md`;
  let idx = 2;
  while (existsSync(path.join(root, folder, candidate))) {
    candidate = `${today}_${safeBase}-${idx}.md`;
    idx++;
  }

  const md =
    `# ${title || safeBase}\n\n` +
    (url ? `> 来源：${url}\n> 收藏时间：${today}\n\n` : `> 收藏时间：${today}\n\n`) +
    `${body || title}\n`;

  const saved = saveWorkspaceNote(home, folder, candidate, md);
  if (!saved.ok) return { ok: false, error: saved.error };
  return {
    ok: true,
    folder,
    name: candidate,
    summary: extractL0Summary(md),
  };
}

/** 拖放本地文件一键入库（支持 md/txt/csv/json/html/srt/vtt 及常见文档纯文本提取） */
export function importDroppedFileToWorkspace(
  home: string,
  input: { fileName: string; content: string; folder?: string },
): { ok: boolean; folder?: WorkspaceFolderId; name?: string; summary?: string; error?: string } {
  const rawName = (input.fileName ?? "").trim();
  if (!rawName) return { ok: false, error: "缺少文件名" };
  const folder: WorkspaceFolderId = WORKSPACE_FOLDERS.some((f) => f.id === input.folder)
    ? (input.folder as WorkspaceFolderId)
    : "20_Wiki";
  const ext = path.extname(rawName).toLowerCase();
  const stem = path
    .basename(rawName, ext)
    .replace(/[\\/:*?"<>|\r\n]/g, " ")
    .replace(/\s+/g, "-")
    .slice(0, 48) || "导入文档";

  let text = (input.content ?? "").trim();
  if (ext === ".html" || ext === ".htm") {
    const parsed = stripHtmlToMarkdown(text);
    text = parsed.text;
  } else if (ext === ".srt" || ext === ".vtt") {
    // 清理字幕时间轴与序号，保留干净可读段落
    text = text
      .replace(/^WEBVTT\s*/i, "")
      .replace(/^\d+\s*$/gm, "")
      .replace(/\d{2}:\d{2}:\d{2}[.,]\d{3}\s*-->\s*\d{2}:\d{2}:\d{2}[.,]\d{3}.*$/gm, "")
      .replace(/\n{3,}/g, "\n\n")
      .trim();
  }
  if (!text) return { ok: false, error: "文件内容为空" };

  const today = new Date().toISOString().slice(0, 10);
  const root = ensurePersonalWorkspace(home);
  let candidate = `${today}_${stem}.md`;
  let idx = 2;
  while (existsSync(path.join(root, folder, candidate))) {
    candidate = `${today}_${stem}-${idx}.md`;
    idx++;
  }

  const md =
    ext === ".md" && text.startsWith("#")
      ? text
      : `# ${stem}\n\n> 来源文件：${rawName} · 导入日期：${today}\n\n${text.slice(0, 120_000)}\n`;

  const saved = saveWorkspaceNote(home, folder, candidate, md);
  if (!saved.ok) return { ok: false, error: saved.error };
  return { ok: true, folder, name: candidate, summary: extractL0Summary(md) };
}
