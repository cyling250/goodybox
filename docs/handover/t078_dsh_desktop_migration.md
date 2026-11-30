# T-078 细档：dsh 桌面端形态迁移（M0/M1 技术细节）

> 归档说明：本文由 /optimize 批 10（2026-11-28）从主档历史任务条目展开成细档，内容依据 T-078 条目与 git 提交 53c7ce8/0185bcf/2c50e70/02f115f 整理。执行智能体：Agent_20261122011419。

## 决策（用户拍板）

官方 Electron 桌面端做主界面；PopTools 退后台服务（托盘+悬浮球+后台工具）；贴桌面日历现状零改动；悬浮球换形态另议（桌面娘立绘/托盘图标候选）。

## M0：官方桌面端形态验证（PASS）

- 官方桌面端 286MB 下载+校验（feed sha512 是 base64 编码）+静默装成功
- 自带 host：OS 分配端口（实测 58771，无 3080 冲突）+ profile 体系与 web 同构（`~/.dsh/profiles/desktop/cordis.patch.yml`）
- mcp-manager 条目移植后，桌面端 host 成功 spawn 我们的 mcp_server（父 PID 22188=Harness 进程）——MCP 桥兼容实锤

## M1：后台化改造 + goody→dsh 全局改名（0185bcf，40 文件 +575/-1799）

- **退役**：DshWindow / WebView2Host / DshRuntime / DshUpdateService / dsh_poc / WebView2Loader 全下线
- **重写**：GoodyModule→DshModule 后台化——唤起=启动/前置官方桌面端 exe，single-instance 实测成立
- **全局改名**：类 / CMake 目标 / AppServices 槽 / Settings 键（dshBallEnabled 等，旧键 fallback）/ 模块 id / 数据路径 goody/daily→dsh/daily / 文案 Goody 管家→DeepSeek Harness
- **ensureDesktopIntegration 三链幂等实测 PASS**：①数据目录迁移 ②AGENTS.md 迁 `~/.dsh/` ③MCP patch command 动态更新（exe 路径变更自愈）
- 构建 0 编译警告 + ctest 全绿 + 拉起实测通过

## M1b 补强（2c50e70 / 02f115f）

- T-077b：缩放切换启动时序缺口 + 运行时 dpr 轮询兜底；SavedDpr 基准精确换算 + overlay 预览 ÷dpr

## 待办 M2

- 安装器编排：联网下载官方桌面端 exe（286MB）静默装（iss [Code] 接线）
- 前提变化（T-080，v0.6.0）：iss 里旧的 dsh 运行时联网下载已摘除（下载地址是死链，且 T-078 起 zip 内运行时已无消费方），编排需按官方桌面端重新接线
- 悬浮球新形态：用户另议（桌面娘立绘 / 托盘图标）

## 条目原文

主档条目已压缩为 3 行检索入口，展开前的原文整段归档在 [archive/tasks-078.md](archive/tasks-078.md)（2026-11-30）。
