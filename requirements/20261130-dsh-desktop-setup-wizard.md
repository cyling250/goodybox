# 📋 需求单：DeepSeek Harness 桌面端安装向导

**一句话目标**：没装桌面端时，GoodyBox 自己下载、校验、静默安装并启动它（带进度条），不再只弹提示
**场景**：项目开发（长期迭代项目的新功能，延续现有 C++/Qt6/Fluent 技术栈）
**交付物**：① core 层安装编排（取官方源→下载→SHA-512 校验→静默装→启动）② Fluent 风格向导窗 ③ DshModule 接线替换旧提示框 ④ 单元测试 ⑤ README/交接文档更新（T-078 M2 关闭）
**关键约束**：仅唤起时触发（悬浮球 / Ctrl+Alt+G / 设置页「打开」）；全自动免确认；GoodyBox 安装包不联网；官方源国内直连；主线程红线（下载写盘走工作线程）
**验收标准**：构建 0 警告 + ctest 全绿；本机真跑一遍：未装 → 进度条下载 286MB → 校验 → 静默装 → 桌面端自动启动；再唤起直接打开桌面端
**AI代决假设**：
- 更新通道用官方 stable 源；安装包缓存在 `%LOCALAPPDATA%\GoodyBox\GoodyBox\dsh-setup\`，装成功即删
- 下载中断可断点续传（整包 SHA-512 校验兜底），网络中断自动重试 3 次；关窗 = 取消下载
- 失败出口：「重试」「手动安装」（调出官方安装程序界面）；向导窗非模态、单实例，不阻塞 GoodyBox 其它功能
- GoodyBox 安装包脚本只改过时注释，不动逻辑
- 不自动 git 提交，验收后再提交

**用户已拍板（2026-11-30）**：仅唤起时触发 / 全自动免确认 / 安装包不接联网、只做应用内向导 / 本机真跑完整流程验收

**背景事实（自查所得）**：
- 旧弹窗（`DshModule::openChat`）文案“重新安装或更新 GoodyBox 时会自动下载安装”已过时：v0.6.0（T-080）摘除了 iss 的联网下载步骤，当前没有任何路径会安装桌面端。
- 官方更新源 `https://download.deepseek.com/dsh-desk/feeds/win-x64/stable.yml`：含安装包直链、大小、base64 编码的 SHA-512；官网固定下载位 `https://download.deepseek.com/desktop/dsh-latest-windows-x64.exe`。均为国内站点，直连实测可用（2026-11-30：版本 0.2.2-rc.5，299,594,368 字节）。
- 官方安装包为 electron-builder NSIS（per-user、`oneClick: false`），支持 `/S` 静默安装；安装位 `%LOCALAPPDATA%\Programs\DeepSeek Harness\`，与现有探测路径一致。
