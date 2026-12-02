// grep 用例：正则命中/glob 过滤/起点限定/上限与坏正则
import { mkdir, mkdtemp, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { createGrepTool } from "../src/tools/grep.ts";

async function tmpWorkspace() {
  const root = await mkdtemp(path.join(tmpdir(), "gah-grep-"));
  await mkdir(path.join(root, "notes"), { recursive: true });
  await writeFile(path.join(root, "a.md"), "# 标题\n剪力墙抗震设计\n", "utf8");
  await writeFile(path.join(root, "notes", "b.md"), "普通行\n剪力墙连梁超筋\n", "utf8");
  await writeFile(path.join(root, "c.txt"), "剪力墙在 c.txt\n", "utf8");
  await writeFile(
    path.join(root, "bin.dat"),
    Buffer.from([0x00, 0x01, 0x02, 0x03]),
  );
  return root;
}

describe("grep 工具", () => {
  it("正则命中多文件，行号与内容正确，二进制跳过", async () => {
    const root = await tmpWorkspace();
    const tool = createGrepTool(root);
    const out = await tool.execute(JSON.stringify({ pattern: "剪力墙" }));
    expect(out).toContain("a.md:2:");
    expect(out).toContain("notes/b.md:2:");
    expect(out).toContain("c.txt:1:");
    expect(out).not.toContain("bin.dat");
  });

  it("glob 过滤与 path 起点限定", async () => {
    const root = await tmpWorkspace();
    const tool = createGrepTool(root);
    const onlyMd = await tool.execute(
      JSON.stringify({ pattern: "剪力墙", glob: "*.md" }),
    );
    expect(onlyMd).toContain("a.md:2:");
    expect(onlyMd).not.toContain("c.txt:1:");
    const onlyNotes = await tool.execute(
      JSON.stringify({ pattern: "剪力墙", path: "notes" }),
    );
    expect(onlyNotes).toContain("notes/b.md:2:");
    expect(onlyNotes).not.toContain("a.md:2:");
  });

  it("无匹配/坏正则/越界起点都以文本返回", async () => {
    const root = await tmpWorkspace();
    const tool = createGrepTool(root);
    expect(await tool.execute(JSON.stringify({ pattern: "不存在词xyz" }))).toContain(
      "无匹配",
    );
    expect(await tool.execute(JSON.stringify({ pattern: "[unclosed" }))).toContain(
      "不是合法正则",
    );
    expect(await tool.execute(JSON.stringify({ pattern: "x", path: "../outside" }))).toContain(
      "越界",
    );
  });
});
