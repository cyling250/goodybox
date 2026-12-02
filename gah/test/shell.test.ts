// shell 用例：执行回显/退出码/超时终止/cwd=工作区/坏入参（Windows cmd 口径）
import { mkdtemp, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { createShellTool } from "../src/tools/shell.ts";

const isWin = process.platform === "win32";

describe("shell 工具", () => {
  it("命令执行回显与退出码", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-shell-"));
    const tool = createShellTool(root);
    const out = await tool.execute(
      JSON.stringify({ command: isWin ? "echo hello-gah" : "echo hello-gah" }),
    );
    expect(out).toContain("退出码 0");
    expect(out).toContain("hello-gah");
  });

  it("cwd 锚在工作区根（相对路径文件可达）", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-shell-"));
    await writeFile(path.join(root, "marker.txt"), "锚点文件", "utf8");
    const tool = createShellTool(root);
    const out = await tool.execute(
      JSON.stringify({
        command: isWin ? "type marker.txt" : "cat marker.txt",
      }),
    );
    expect(out).toContain("退出码 0");
    expect(out).toContain("锚点文件");
  });

  it("非零退出码如实上报", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-shell-"));
    const tool = createShellTool(root);
    const out = await tool.execute(
      JSON.stringify({ command: isWin ? "cmd /c exit 3" : "exit 3" }),
    );
    expect(out).toContain("退出码 3");
  });

  it("超时终止并留已产出输出", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-shell-"));
    const tool = createShellTool(root);
    const out = await tool.execute(
      JSON.stringify({
        command: isWin
          ? "ping -n 30 127.0.0.1 > nul"
          : "sleep 30",
        timeoutMs: 1500,
      }),
    );
    expect(out).toContain("超时");
  }, 15000);

  it("坏入参与空命令以文本返回", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-shell-"));
    const tool = createShellTool(root);
    expect(await tool.execute("not json")).toContain("不是合法 JSON");
    expect(await tool.execute(JSON.stringify({ command: "   " }))).toContain("缺少");
  });
});
