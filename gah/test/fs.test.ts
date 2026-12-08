// fs 围栏工具用例：越界拒绝/大小写不敏感/建父目录/截断/坏入参
import { existsSync } from "node:fs";
import { mkdtemp, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { createFsTool, resolveWithin } from "../src/tools/fs.ts";

async function tmpRoot(): Promise<string> {
  return mkdtemp(path.join(tmpdir(), "gah-fs-"));
}

describe("resolveWithin 围栏", () => {
  it("接受围栏内路径（含根自身）", async () => {
    const root = await tmpRoot();
    expect(resolveWithin(root, "a/b.txt")).toBe(path.resolve(root, "a/b.txt"));
    expect(resolveWithin(root, ".")).toBe(path.resolve(root));
  });

  it("拒绝越界：..、外部绝对路径、嵌套逃逸", async () => {
    const root = await tmpRoot();
    expect(() => resolveWithin(root, "../escape.txt")).toThrow(/越界/);
    expect(() => resolveWithin(root, "C:/Windows/evil.txt")).toThrow(/越界/);
    expect(() => resolveWithin(root, "sub/../../escape.txt")).toThrow(/越界/);
  });

  it("Windows 大小写不敏感：大写盘符/目录名不误判越界", async () => {
    const root = await tmpRoot();
    const upper = path.resolve(root).toUpperCase();
    const abs = resolveWithin(upper, "Notes/X.md");
    expect(abs.toLowerCase().startsWith(root.toLowerCase())).toBe(true);
  });
});

describe("fs 工具 execute", () => {
  it("write_file 建父目录并写回；read_file 读回一致", async () => {
    const root = await tmpRoot();
    const tool = createFsTool(root);
    const written = await tool.execute(
      JSON.stringify({ action: "write_file", path: "memory/notes/a.md", content: "内容一" }),
    );
    expect(written).toContain("已写入");
    const read = await tool.execute(
      JSON.stringify({ action: "read_file", path: "memory/notes/a.md" }),
    );
    expect(read).toBe("内容一");
  });

  it("read_file 截断超限文件", async () => {
    const root = await tmpRoot();
    const tool = createFsTool(root);
    const big = "x".repeat(300 * 1024);
    await tool.execute(JSON.stringify({ action: "write_file", path: "big.txt", content: big }));
    const read = await tool.execute(JSON.stringify({ action: "read_file", path: "big.txt" }));
    expect(read).toContain("已截断");
    expect(read.length).toBeLessThan(300 * 1024);
  });

  it("read_file 行区间（批 1-4）：start_line/max_lines 分段读取，首行标注区间", async () => {
    const root = await tmpRoot();
    const tool = createFsTool(root);
    const content = Array.from({ length: 30 }, (_, i) => `第${i + 1}行`).join("\n");
    await tool.execute(JSON.stringify({ action: "write_file", path: "rows.txt", content }));

    const window = await tool.execute(
      JSON.stringify({ action: "read_file", path: "rows.txt", start_line: 5, max_lines: 3 }),
    );
    const lines = window.split("\n");
    expect(lines[0]).toBe("第 5–7 行 / 共 30 行");
    expect(lines.slice(1)).toEqual(["第5行", "第6行", "第7行"]);
    expect(window).not.toContain("第8行");

    // 只有 max_lines：从头读；只有 start_line：读到尾
    const head = await tool.execute(
      JSON.stringify({ action: "read_file", path: "rows.txt", max_lines: 2 }),
    );
    expect(head.split("\n")[0]).toBe("第 1–2 行 / 共 30 行");
    const tail = await tool.execute(
      JSON.stringify({ action: "read_file", path: "rows.txt", start_line: 29 }),
    );
    expect(tail.split("\n")[0]).toBe("第 29–30 行 / 共 30 行");

    // 不给行参：行为不变（无区间头）
    const full = await tool.execute(JSON.stringify({ action: "read_file", path: "rows.txt" }));
    expect(full.split("\n")[0]).toBe("第1行");
  });

  it("list_dir 列条目与空目录语义", async () => {
    const root = await tmpRoot();
    const tool = createFsTool(root);
    await tool.execute(JSON.stringify({ action: "write_file", path: "a.txt", content: "1" }));
    const listing = await tool.execute(JSON.stringify({ action: "list_dir", path: "." }));
    expect(listing).toContain("a.txt");
    const empty = await tool.execute(JSON.stringify({ action: "list_dir", path: "empty-missing" }));
    expect(empty).toContain("错误");
  });

  it("坏 JSON / 缺参 / 未知动作 / 越界写入都以文本错误返回", async () => {
    const root = await tmpRoot();
    const tool = createFsTool(root);
    expect(await tool.execute("not json")).toContain("不是合法 JSON");
    expect(await tool.execute(JSON.stringify({ action: "read_file" }))).toContain("缺少");
    expect(await tool.execute(JSON.stringify({ action: "teleport", path: "." }))).toContain("未知动作");
    expect(
      await tool.execute(JSON.stringify({ action: "write_file", path: "../evil.txt", content: "x" })),
    ).toContain("越界");
  });

  it("str_replace 全部出现处替换并计数；未出现报错", async () => {
    const root = await tmpRoot();
    const tool = createFsTool(root);
    await tool.execute(
      JSON.stringify({
        action: "write_file",
        path: "doc.md",
        content: "剪力墙A 剪力墙B 普通墙",
      }),
    );
    const out = await tool.execute(
      JSON.stringify({ action: "str_replace", path: "doc.md", old: "剪力墙", new: "框架柱" }),
    );
    expect(out).toContain("已替换 2 处");
    const read = await tool.execute(JSON.stringify({ action: "read_file", path: "doc.md" }));
    expect(read).toBe("框架柱A 框架柱B 普通墙");
    const missing = await tool.execute(
      JSON.stringify({ action: "str_replace", path: "doc.md", old: "不存在串", new: "x" }),
    );
    expect(missing).toContain("未出现");
    expect(
      await tool.execute(JSON.stringify({ action: "str_replace", path: "doc.md", old: "", new: "x" })),
    ).toContain("需要 old");
  });
});

// ---- 批 2 追加：写入上限（write_file 内容 / str_replace 目标文件 >2MB
// 拒绝，防内存失控；read 256KB cap 同思路）。≤上限行为逐字节不变。----
describe("fs 工具写入上限（批2）", () => {
  const CAP = 2 * 1024 * 1024;

  it("write_file 3MB 拒写返回错误文案且不落盘；恰等于 2MB 上限成功", async () => {
    const root = await tmpRoot();
    const tool = createFsTool(root);
    const over = await tool.execute(
      JSON.stringify({ action: "write_file", path: "big.txt", content: "a".repeat(3 * 1024 * 1024) }),
    );
    expect(over).toContain("错误");
    expect(over).toContain("写入超限");
    expect(existsSync(path.join(root, "big.txt"))).toBe(false); // 拒写不落盘
    const boundary = await tool.execute(
      JSON.stringify({ action: "write_file", path: "edge.txt", content: "a".repeat(CAP) }),
    );
    expect(boundary).toBe(`已写入 ${CAP} 字节 → edge.txt`); // 边界值放行
    expect(existsSync(path.join(root, "edge.txt"))).toBe(true);
  });

  it("str_replace 目标文件 >2MB 拒绝；文件不存在错误形态不变", async () => {
    const root = await tmpRoot();
    const tool = createFsTool(root);
    await writeFile(path.join(root, "huge.txt"), "x".repeat(3 * 1024 * 1024), "utf8");
    const out = await tool.execute(
      JSON.stringify({ action: "str_replace", path: "huge.txt", old: "x", new: "y" }),
    );
    expect(out).toContain("错误");
    expect(out).toContain("文件超限");
    const missing = await tool.execute(
      JSON.stringify({ action: "str_replace", path: "no-such.txt", old: "x", new: "y" }),
    );
    expect(missing).toContain("文件不存在或不可读"); // stat 失败回落既有错误形态
  });
});
