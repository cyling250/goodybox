# T-151 细档：shell 工具 Windows cmd 引号口径根修（P-135）

> 任务：T-150 修复（0.8.1-debug）后定时三件套 12:00/14:00 仍报 `LoopError: 超过回合上限 32`，用户问「是因为没有拉起最新吗」。
> 执行智能体：Agent_20261216102200。状态：**已完成**，代码已推（dcaf1f4）+ v0.8.2-debug 预发布（484369905）；待 16:00 定时任务实跑复核。

## 排查结论（先回答「是不是没拉起最新」）

不是。查进程与包：GoodyBox.exe PID 1612 启动于 11:33（0.8.1 重链后），GAH 侧车 PID 12380 启动于 11:34（`node F:/GoodyBox/desktop/gah/src/main.ts`），goodybox-cli tools 29 件；12:00/14:00 仍败是另有真凶。

## 真凶（P-135）

- 截图/outbox 错误：`\"F:/GoodyBox/desktop/build/Release/goodybox-cli.exe\" 不是内部或外部命令`（带 `\"` 字面转义）。
- `gah/src/tools/shell.ts` 原代码：
  ```ts
  spawn(process.env.ComSpec ?? "cmd.exe", ["/c", args.command], { ... })
  ```
  command 字符串为 `"%GOODYBOX_CLI%" activity_daily --json "{\"since\":\"...\"}"`（含空格 + 引号）。
  Node/libuv 对含空格的参数**整串再加一层引号**，并把内部 `"` 转义成 `\"`：
  cmd 实际收到 `"\"%GOODYBOX_CLI%\" activity_daily ..."`。cmd.exe 不认反斜杠转义，把 `\"F:/.../exe\"` 当命令名 → 不是内部或外部命令。
- 为何之前没抓到：T-127 时代提示词用 bash 口径（命令不以引号开头，libuv 只加外层引号 cmd 能剥）；T-138/T-147 改 cmd 口径 `"%GOODYBOX_CLI%"` 后即全败。旧 shell 测试命令都不带引号；上一轮 Python subprocess 探针传原始串也无 libuv 这层转义，导致误判「cmd 对正斜杠引号路径没问题」。

## 复现与修复验证

- Node 探针（`temp_scripts/script_20261216_1410_node_spawn_probe.js`）：原口径三类命令全部 exit 1 +「不是内部或外部命令」。
- 变体探针（`script_20261216_1415_node_spawn_variants.js`）：
  - `spawn(cmd, ["/c", command], {verbatim:true})` → exit 1（cmd 引号规则不认外层）
  - `spawn(cmd, ["/d","/s","/c", '"'+command+'"'], {windowsVerbatimArguments:true})` → exit 0（正确返回 activity JSON）
  - `spawn(command, {shell:true})` → exit 0（Node 内部即 /d /s /c + verbatim）
- 修复（dcaf1f4）：shell.ts Windows 分支改 `/d /s /c` + 外层加引号 + `windowsVerbatimArguments: true`；`GAH_SHELL` 覆盖分支不变。
- 回归：`gah/test/shell.test.ts` 加「win32 引号路径开头 + 引号参数（含空格路径）」用例；vitest **239** 绿 + tsc 净。
- e2e：重启侧车后（先杀 12380，看门狗 5s 拉起 30224）用 `createShellTool` 实跑三条原命令：
  - activity_daily --since 12:00 → 退出码 0（12.5KB JSON）
  - digest_read_daily date=2026-12-16 → 退出码 0（exists:false）
  - todo_list → 退出码 0（count 7）

## 发布（v0.8.2-debug）

- 版本两处 bump 0.8.2（dbaef8b）+ tag v0.8.2-debug 推送；master 已推至 dbaef8b（docs 入档另笔）。
- 打包补口：**ISCC 前必须跑 `python scripts/pack_gah_runtime.py`**（铺 build/Release/gah：src 47 文件 + web + package.json + node_modules 4689 文件）。0.8.1-debug 漏跑此项，安装包缺 GAH 运行时；本次 0.8.2 已铺（包 67.9MB→78.5MB），ISCC `GoodyBox-Setup-0.8.2-20261216_1441.exe` 78,543,064B。
- GitHub Release v0.8.2-debug（id 484369905，prerelease=true，curl -T 上传 state=uploaded）；0.8.1-debug（484224228）为失效预发布，保留未删。
- 本机：杀 0.8.1 实例 → 全量重链 0.8.2 → pack_gah_runtime → ISCC → PowerShell 拉起 PID 30008，GAH 侧车 PID 18076。

## 待复核（14:53 已 E2E 复核成功）

- ✅ 2026-12-16 14:53 临时把 `builtin-overrides.json` 的 `digestCron` 设为 `53 14 * * *` 触发真实调度：inbox 新事件 `schedule` 14:53:30 → GAH `run-finished`（**13 轮**，promptTokens 114146，非 LoopError）→ `dsh/daily/2026-12-16.md` 14:53 生成（1212B，含 14:00–14:53 增量日报）；配置已恢复默认并删除临时 override 文件。16:00 及后续每 2 小时任务按默认 `0 */2 * * *` 正常调度。
- 0.8.1-debug 的 GitHub Release/tag 是否删除（失效预发布，待用户定）。
