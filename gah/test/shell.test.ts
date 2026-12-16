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

  // R5-04（win32）：直子秒退、孙进程握住管道——close 不来、超时回调仍会触发；
  // 此前无条件 taskkill /T /F 会对一个可能已被系统复用 PID 的进程整树强杀。
  // 现口径：杀前验直子 exitCode/signalCode（C++ pidIsNode 杀前验名先例同源），
  // 直子已退即放弃强杀。本用例为构造性锁定：验证守卫场景下超时文案照常返回
  // 且孙进程存活（按命令行独有标记串观察，不按 pid——正是被复用的 pid 不可信）。
  // 判定力边界：守卫被删时 taskkill 对死 PID 空枪报错、孙进程不受影响，
  // 本用例不会变红（误杀只在 4s 窗内 PID 恰被复用才发生，不可稳定构造）——
  // 守卫正确性由代码审查与 timer/close 竞争推演保证，此处锁现状不锁回归。
  // 收尾按标记串定点清场，测试机不留活口
  it.skipIf(!isWin)("win32 直子已退不再整树强杀：超时返回且孙进程存活", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-shell-"));
    const tool = createShellTool(root);
    const marker = `gah-shell-grand-${process.pid}-${Date.now()}-${Math.random().toString(36).slice(2, 8)}`;
    await writeFile(
      path.join(root, "sleepy.mjs"),
      "console.log(process.argv[2]);setTimeout(() => {}, 120000);\n",
      "utf8",
    );
    // runner 秒退前拉起握管道的孙进程：detached 必需（实测 2026-12-06）——非
    // detached 的孙进程随 cmd 隐藏控制台一并消亡，管道即刻 EOF、close 立即
    // 来，构不成误杀窗；stdio inherit 继承工具侧管道，孙不死管道不 EOF，
    // 直子 exit 后 close 不来，超时回调恰好落在窗内。unref 让 runner 秒退。
    // windowsHide 防 detached 孙进程在桌面闪控制台窗
    await writeFile(
      path.join(root, "runner.mjs"),
      'import { spawn } from "node:child_process";\n' +
        'const g = spawn(process.execPath, ["sleepy.mjs", process.argv[2]], { detached: true, windowsHide: true, stdio: ["ignore", "inherit", "inherit"] });\n' +
        "g.unref();\n",
      "utf8",
    );
    const out = await tool.execute(
      JSON.stringify({ command: `node runner.mjs ${marker}`, timeoutMs: 4000 }),
    );
    expect(out).toContain("超时");
    // 孙进程应存活（未被整树强杀）：轮询标记串至多 2s
    let line = "";
    for (let i = 0; i < 10; i++) {
      line = await nodeCmdlinesWith(marker);
      if (line.includes(marker)) break;
      await sleep(200);
    }
    expect(line.includes(marker), `孙进程应存活（直子已退不整树强杀），实际：${line.slice(0, 200)}`).toBe(true);
    // 定点清场：按标记串找到 node.exe 强杀并轮询至消失（限名防误伤/自杀）
    await new Promise<void>((resolve) => {
      execFile(
        "powershell.exe",
        [
          "-NoProfile",
          "-Command",
          `Get-CimInstance Win32_Process | ` +
            `Where-Object { $_.Name -eq 'node.exe' -and $_.CommandLine -like '*${marker}*' } | ` +
            `ForEach-Object { Stop-Process -Id $_.ProcessId -Force }`,
        ],
        { timeout: 10_000 },
        () => resolve(),
      );
    });
    for (let i = 0; i < 20; i++) {
      line = await nodeCmdlinesWith(marker);
      if (!line.includes(marker)) break;
      await sleep(200);
    }
    expect(line.includes(marker), `清场失败，残留：${line.slice(0, 200)}`).toBe(false);
  }, 20000);

  it("坏入参与空命令以文本返回", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-shell-"));
    const tool = createShellTool(root);
    expect(await tool.execute("not json")).toContain("不是合法 JSON");
    expect(await tool.execute(JSON.stringify({ command: "   " }))).toContain("缺少");
  });

  // P-135 回归：命令以带引号路径开头（路径含空格）时必须能执行——此前
  // spawn(cmd, ["/c", command]) 被 libuv 把内部引号转成 \"，cmd 报「不是
  // 内部或外部命令」（定时三件套全数失败的真实根因）
  it.skipIf(!isWin)("win32 引号路径开头 + 引号参数（含空格路径）可执行", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah shell "));
    const bat = path.join(root, "echo arg.cmd");
    await writeFile(bat, "@echo off\r\necho CHILD-GOT:%1\r\n", "utf8");
    const tool = createShellTool(root);
    const out = await tool.execute(
      JSON.stringify({ command: `"${bat}" "arg with space"` }),
    );
    expect(out).toContain("退出码 0");
    expect(out).toContain("CHILD-GOT:");
    expect(out).toContain("arg with space");
  });
});

// ---- R5-T04（运行 #5 批 D）追加：spawn error 防御分支——shell 解释器路径
// 不存在（GAH_SHELL 指向缺失文件）→ child.on("error") 以文本回「无法启动」
// 且不抛不挂起（模型可读文案自纠，而非工具层异常炸轮）。----
describe("shell 工具（spawn error 防御分支）", () => {
  it("GAH_SHELL 指向不存在路径 → 文本回「无法启动命令」，不抛不挂起", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-shell-"));
    const tool = createShellTool(root);
    const prev = process.env.GAH_SHELL;
    process.env.GAH_SHELL = path.join(root, "no-such-shell.exe");
    try {
      const t0 = Date.now();
      const out = await tool.execute(
        JSON.stringify({ command: "echo hi", timeoutMs: 8000 }),
      );
      expect(out).toContain("无法启动命令");
      expect(out).toContain("ENOENT"); // 原生失败原因透传（String(err)）
      // error 事件即刻结算并清掉超时计时器：不等 60s 默认超时（此处 6s 线为余量）
      expect(Date.now() - t0).toBeLessThan(6000);
    } finally {
      if (prev === undefined) delete process.env.GAH_SHELL;
      else process.env.GAH_SHELL = prev;
    }
  }, 15000);
});
