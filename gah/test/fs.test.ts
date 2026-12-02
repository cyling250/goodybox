// fs 围栏工具用例：越界拒绝/大小写不敏感/建父目录/截断/坏入参
import { mkdtemp } from "node:fs/promises";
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
});
