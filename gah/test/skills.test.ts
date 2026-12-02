// skills 用例：frontmatter 解析/目录扫描缺省/坏技能跳过/提示词摘要注入
import { mkdir, mkdtemp, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { loadSkills, parseSkillFrontmatter } from "../src/skills/loader.ts";
import { buildSystemPrompt } from "../src/prompt/prompt.ts";

async function tmpSkillsRoot() {
  const root = await mkdtemp(path.join(tmpdir(), "gah-skills-"));
  await mkdir(path.join(root, "translate-help"), { recursive: true });
  await writeFile(
    path.join(root, "translate-help", "SKILL.md"),
    '---\nname: translate-help\ndescription: 划词翻译话术与术语表用法\n---\n\n# 正文\n按需读取。\n',
    "utf8",
  );
  await mkdir(path.join(root, "note-style"), { recursive: true });
  await writeFile(
    path.join(root, "note-style", "SKILL.md"),
    "---\ndescription: 笔记三段式：现状/结论/待办\n---\n正文说明。\n",
    "utf8",
  );
  await mkdir(path.join(root, "not-a-skill"), { recursive: true });
  return root;
}

describe("parseSkillFrontmatter", () => {
  it("抽 name/description，容忍引号与缺失", () => {
    expect(
      parseSkillFrontmatter('---\nname: "a b"\ndescription: 说明文字\n---\n正文'),
    ).toEqual({ name: "a b", description: "说明文字" });
    expect(parseSkillFrontmatter("无 frontmatter")).toEqual({});
  });
});

describe("loadSkills + 提示词注入", () => {
  it("扫描子目录 SKILL.md；无 name 用目录名；无 SKILL.md 跳过", async () => {
    const root = await tmpSkillsRoot();
    const skills = await loadSkills(root);
    expect(skills.map((s) => s.name)).toEqual(["note-style", "translate-help"]); // 排序
    expect(skills[0].description).toContain("三段式");
    expect(skills[1].description).toContain("术语表");

    const prompt = await buildSystemPrompt({ home: root, skills });
    expect(prompt).toContain("技能摘要");
    expect(prompt).toContain("translate-help：划词翻译话术");
    expect(prompt).toContain("skills/translate-help/SKILL.md"); // JIT 读取提示
  });

  it("技能根不存在 = 空面，提示词无技能段", async () => {
    const skills = await loadSkills(path.join(tmpdir(), "gah-no-skills-xyz"));
    expect(skills).toEqual([]);
    const prompt = await buildSystemPrompt({ home: tmpdir(), skills });
    expect(prompt).not.toContain("技能摘要");
  });
});
