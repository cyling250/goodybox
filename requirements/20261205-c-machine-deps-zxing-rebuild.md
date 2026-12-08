# 📋 需求单：C 机依赖补齐与重建（zxing 漏装收口）
**一句话目标**：把 C 机（E:\goodybox）开发环境补齐到与远端一致——补装漏装的 zxing、带二维码识别重建 build/Release、全量验证、恢复 GoodyBox 常驻，并把漏装成因入档交接文档。
**场景**：项目开发——接手已有项目（GoodyBox v0.6.1 开发树，Qt 6.8.3 + MSVC + GAH Node 侧车）的环境配置
**交付物**：①tools/zxing 就位且 CMake 配置期输出 `QR: zxing-cpp enabled`；②build/Release 重链（GoodyBox.exe + 9 个 goodybox_mcp_<模块>.exe），退出码 0、代码警告 0、时间戳晚于 511602f；③验证全绿（ctest 119 槽无跳过 / vitest 154 / tsc 干净）；④GoodyBox 拉起常驻、GAH 侧车随启；⑤docs/handover.md 入档（T 条目 + P-116 + 台账）并随本需求单提交推送
**关键约束**：不 taskkill 强杀 GoodyBox（P-080）；构建日志落文件并显式取退出码（P-106）；不读取、不外传 GoodyBox.ini 与 config.json 中的 API Key；不重打、不发布 v0.6.1 安装包；不改产品代码
**验收标准**：交付物①~⑤全部满足；ctest Totals 为 119 passed / 0 skipped；进程表有 GoodyBox.exe 与 GAH 侧车 node；工作区干净且与 origin/master 一致
**AI代决假设**：①范围 = 上一轮汇报的三项待定事项，不含重打安装包与发版（用户选择题确认「暂不处理」）
- ②handover 改动直接在 master 提交并推送，沿用本项目惯例（用户选择题确认）；③构建后拉起 GoodyBox（用户选择题确认），自启注册表项不动
- ④编号取主档最大号加一（T-124、P-116），提交前已拉取并确认远端无新提交；若与另一台机器后续撞号，合并时改号
