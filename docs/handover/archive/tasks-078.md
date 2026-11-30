# 归档分册：T-078（原主档历史任务区剪切，2026-11-30 归档压实）

> 归档 = 原文整段剪切搬移，条目搬入即定稿，只增不改。主档保留 3 行检索入口，技术细节见 handover/t078_dsh_desktop_migration.md。

### T-078 dsh 桌面端形态迁移（M0 验证完成）
- **执行智能体**：Agent_20261122011419
- **结果**：✅ M0 全链验证 PASS。用户拍板：官方 Electron 桌面端做主界面，
  PopTools 退后台服务，贴桌面日历现状零改动，悬浮球换形态（另议）。M0：
  官方桌面端 286MB 下载+校验（feed sha512 是 base64 编码）+静默装成功；
  **自带 host（OS 分配端口 58771，无 3080 冲突）+ profile 体系与 web 同构
 （~/.dsh/profiles/desktop/cordis.patch.yml）**；mcp-manager 条目移植后
  桌面端 host 成功 spawn 我们的 mcp_server（父 PID 22188=Harness 进程）
- **M1 已落码+提交（0185bcf，40 文件 +575/-1799）**：DshWindow/WebView2Host/
  DshRuntime/DshUpdateService/dsh_poc/WebView2Loader 全退役；GoodyModule→
  DshModule 后台化重写（唤起=启动/前置桌面端 exe，single-instance 实测
  成立）；goody→dsh 全局改名（类/CMake 目标/AppServices 槽/Settings 键
  dshBallEnabled 等+旧键 fallback/模块 id/数据路径 goody/daily→dsh/daily/
  文案 Goody 管家→DeepSeek Harness）；ensureDesktopIntegration 三链幂等
  （目录迁移/AGENTS.md 迁 ~/.dsh/MCP patch command 动态更新）实测 PASS；
  构建 0 编译警告+ctest 全绿+拉起实测通过
- 待办 M2：安装器编排（联网下载官方桌面端 exe 286MB 静默装；iss 旧 dsh
  运行时下载已随 v0.6.0 摘除，见 T-080）；悬浮球
  新形态（用户另议：桌面娘立绘/托盘图标）
