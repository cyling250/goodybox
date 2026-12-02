// ============================================================
// 技能加载器（蓝图 §3 src/skills）：SKILL.md 目录格式，兼容 DSH 格式
// （每个技能一个子目录，SKILL.md 带 YAML frontmatter name/description）。
// 提示词只注入技能摘要（稳定前缀①层），正文按需由 agent 经 fs 工具
// JIT 读取——对齐 memory 专文「索引自动注入、主题 JIT」分工。
// ============================================================

import { promises as fs } from "node:fs";
import path from "node:path";

export interface SkillSummary {
  name: string;
  description: string;
  /** SKILL.md 绝对路径（agent 用 fs 工具读取正文时需要相对路径——以工作区根转换） */
  hint: string;
}

const SKILLS_SCAN_CAP = 100;

/** 解析 SKILL.md 的 frontmatter（name/description 两键，无 yaml 依赖） */
export function parseSkillFrontmatter(raw: string): { name?: string; description?: string } {
  const m = /^---\r?\n([\s\S]*?)\r?\n---/.exec(raw);
  if (!m) return {};
  const out: { name?: string; description?: string } = {};
  for (const line of m[1].split(/\r?\n/)) {
    const kv = /^(\w[\w-]*):\s*(.+)$/.exec(line.trim());
    if (!kv) continue;
    const value = kv[2].trim().replace(/^["']|["']$/g, "");
    if (kv[1] === "name") out.name = value;
    else if (kv[1] === "description") out.description = value;
  }
  return out;
}

/** 扫描技能根：每子目录一个 SKILL.md；name 缺省取目录名，description 缺省跳过摘要保留 */
export async function loadSkills(skillsRoot: string): Promise<SkillSummary[]> {
  let entries: Array<{ isDirectory: () => boolean; name: string }>;
  try {
    entries = await fs.readdir(skillsRoot, { withFileTypes: true });
  } catch {
    return []; // 无技能目录 = 空面
  }
  const skills: SkillSummary[] = [];
  for (const e of entries.slice(0, SKILLS_SCAN_CAP)) {
    if (!e.isDirectory()) continue;
    const skillFile = path.join(skillsRoot, e.name, "SKILL.md");
    let raw: string;
    try {
      raw = await fs.readFile(skillFile, "utf8");
    } catch {
      continue; // 无 SKILL.md 的目录不是技能
    }
    const fm = parseSkillFrontmatter(raw);
    const description = fm.description ?? raw.split(/\r?\n/).find((l) => l.trim() && !l.startsWith("---")) ?? "";
    skills.push({
      name: fm.name ?? e.name,
      description: description.slice(0, 200),
      hint: `${e.name}/SKILL.md`,
    });
  }
  skills.sort((a, b) => a.name.localeCompare(b.name));
  return skills;
}
