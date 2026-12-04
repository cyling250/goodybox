// shell 用例：执行回显/退出码/超时终止/cwd=工作区/坏入参（Windows cmd 口径）
import { execFile } from "node:child_process";
import { mkdtemp, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { createShellTool } from "../src/tools/shell.ts";

const isWin = process.platform === "win32";
const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

/** 按「命令行含独有标记串」过滤本机 node 进程（PowerShell CIM 查询；
 *  tasklist 只能按映像名过滤，会误伤测试机其他 node 进程——红线）。
 *  命令串只用单引号：execFile 传参不吃 shell，内嵌双引号会被转义层弄碎 */
function nodeCmdlinesWith(marker: string): Promise<string> {
  return new Promise((resolve) => {
    execFile(
      "powershell.exe",
      [
        "-NoProfile",
        "-Command",
        `(Get-CimInstance Win32_Process | ` +
          `Where-Object { $_.Name -eq 'node.exe' -and $_.CommandLine -like '*${marker}*' }).CommandLine`,
      ],
      { timeout: 10_000 },
      (err, stdout) => resolve(String(stdout ?? "")),
    );
  });
}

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

  // 工单批3-6：stdin 显式断开——`more` 读 stdin，此前默认 pipe 且从不关闭
  // 会干等 60s 超时；现在空设备 EOF 近即时返回
  it("读 stdin 的命令（more/cat）近即时返回而非干等超时", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-shell-"));
    const tool = createShellTool(root);
    const t0 = Date.now();
    const out = await tool.execute(
      JSON.stringify({ command: isWin ? "more" : "cat", timeoutMs: 8000 }),
    );
    expect(out).toContain("退出码");
    expect(Date.now() - t0, "应在远小于超时的时限内返回").toBeLessThan(6000);
  }, 15000);

  // 工单批3-5（win32）：超时杀进程树——cmd 拉起的孙 node 长睡，超时后按
  // 命令行独有标记串断言无残留（不误伤测试机其他 node 进程）。
  // 长睡脚本落盘 + 标记串走 argv：内嵌引号的 node -e 经 cmd 引号剥离会被
  // 截断（实测立即退出 0），无引号命令行才可靠
  it.skipIf(!isWin)("win32 超时 taskkill /T /F：cmd 拉起的孙进程无残留", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-shell-"));
    const tool = createShellTool(root);
    // 独有标记串（pid+时间戳+随机段），孙 node 命令行携带，收尾按它过滤
    const marker = `gah-shell-tree-${process.pid}-${Date.now()}-${Math.random().toString(36).slice(2, 8)}`;
    await writeFile(
      path.join(root, "sleepy.mjs"),
      "console.log(process.argv[2]);setTimeout(() => {}, 120000);\n",
      "utf8",
    );
    const command = `node sleepy.mjs ${marker}`;
    const out = await tool.execute(JSON.stringify({ command, timeoutMs: 1500 }));
    expect(out).toContain("超时");
    // taskkill 异步收尾：轮询至标记进程消失（至多 4s），仍可见即残留失败
    let line = "";
    for (let i = 0; i < 20; i++) {
      await sleep(200);
      line = await nodeCmdlinesWith(marker);
      if (!line.includes(marker)) break;
    }
    expect(line.includes(marker), `孙进程应被整树收口，残留：${line.slice(0, 200)}`).toBe(false);
  }, 20000);

  it("坏入参与空命令以文本返回", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-shell-"));
    const tool = createShellTool(root);
    expect(await tool.execute("not json")).toContain("不是合法 JSON");
    expect(await tool.execute(JSON.stringify({ command: "   " }))).toContain("缺少");
  });
});
