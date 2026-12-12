> 归档自主档当前任务区 2026-12-12 · Agent_20261212195000 · 原文无损剪切（T-138~T-140 已随 v0.7.0 发版结项）

**T-139 GAH 网页主题化+六条真机反馈（2026-12-11 落码+测试绿+生产重链；已提交 0c42c1b 并随 v0.7.0 发版）**
- 目标：用户六条——①配色下拉删色示例（渲染坏，用户裁决直接删）②③GAH 网页配色跟主题（颜色模式浅/深+方向 accent）④技能页全文展开收不回⑤网页解释文案收 ⓘ⑥收件箱撤派活入口。需求单 [requirements/20261211-gah-web-theme.md](../requirements/20261211-gah-web-theme.md)
- 已完成：桌面=配色下拉纯文字项+GahModule 落 GAH_HOME/ui-theme.json（mode/accent/accentHover/accentSoft/onAccent，settingsChanged 即重写）；gah=gateway GET /ui/theme（路由表 47 条）+web 浅色 CSS 块（Fluent light 官方中性色）+accent 注入（fetch /ui/theme 失败静默保持深色）+弹性侧划线标签色浅色适配+全文 toggle 收起隐藏外挂 pre（bug=pre 在 details 外收起不隐藏）+19 处解释文案收 .info-i（CSS 圆圈 i+原生 title）+收件箱撤 wakeInput/wakeSend（/wake 端点与 Ctrl+Alt+G 原生卡保留）
- 验证：build 全量 0 代码警告；ctest **149 绿**；gah vitest **236 绿**（+/ui/theme 3 断言组+路由表 47 条）+ tsc 干净；生产重链 exe 11:4x 拉起 20108，ui-theme.json 实证落盘（宣纸墨朱深色 accent）
- **T-139c 追加（用户批注「内部工具不该放原生设置，AI 用的都进 GAH 界面」）**：原生「内部工具」页撤除（顺带消 fromLatin1 中文标题乱码）；管理面迁 GAH 网页 MCP 页（九模块卡+31 件逐工具开关）；门禁存储自 GoodyBox.ini 迁 GAH_HOME/ui-cli-tools.json（{disabled:[短名…]}，gateway GET /cli/tools（spawn GOODYBOX_CLI tools 5s 守护）+POST /cli/toggle 读写，CLI 现读即生效）；域工具描述符补 module 字段；Settings cliToolEnabled 两方法删除。gah vitest 238 绿+网络端点用例补全
- **T-139b 追加（用户截图报「选主题后 GAH 网页仍是旧蓝」）**：根因=主按钮用 `--accent-strong`（写死的默认蓝 #416fdc），桌面只注入了 accent 系四件没含 strong——GahModule 补下 accentStrong（=accentPressed）/accentStrongHover（=accentHover），网页注入 strong 系两键 + **15s 轮询跟随**（通用页选主题网页 15s 内变色，免手动刷新）；浅色块 strong 回退值改中性灰（不再出现旧蓝）；gateway DEFAULT_THEME/用例同步七字段。验证：vitest 236 绿+tsc 净+生产重链 exe 拉起 46644，ui-theme.json 实证含 strong 七字段
- **T-140 追加（用户六条设置重构）**：①快捷键页撤除、热键组整体迁通用第三组（录入/恢复默认/状态行原样）②导航九项新序=通用/GAH智能体/桌面日历/收纳盒/截图/翻译/全盘秒搜/活动监控/同步（智能体改名 GAH智能体、截图与贴图改名截图）③通用删 GoodyBox 简介卡（仅 开机启动/外观/快捷键 三组）④配色方向改名主题⑤GAH 页两组合一「GAH 管家」仅 常驻/运行状态/设置界面 三卡（删对话入口卡——对话=Ctrl+G；删归纳待办开关卡）⑥归纳待办并入默认任务：AgentInboxModule 直写、builtinTaskText 去 todoEnabled 参数（kClosingTodoOff 退役）、Settings::agentTodoAutoManage 删除⑦围栏扩展：fs/grep 接受附加授权根=GoodyBox 数据目录（%LOCALAPPDATA%\GoodyBox，软件数据文件可自由读写；运行文件与之外仍先请示），agents-seed 双禁令与 persona 口径同步；grep 修复=T-140 首版改 rootAbs 破坏相对前缀语义（测试当场抓），回退为工作区内原语义/附加根内搜索根改设两分支
- 待用户：①真机——设置九项新序与命名、通用三组、GAH 页一组三卡、归纳任务默认含待办整理、AI 改数据目录文件生效 ②工作树未提交（T-138~T-140）待令

- 关键上下文：主题通道=ui-theme.json 文件（网页加载取一次，刷新生效——与桌面其余窗口重开生效同口径）；网页浅色中性色=Fluent light 官方值（不逐方向做中性色）；ETI 弹性划线标签色随主题重涂（硬编码 RGB 改 setPalette）

**T-138 AI 日历控制改 CLI 路线（2026-12-11 落码+测试绿+生产重链；已提交 0c42c1b 并随 v0.7.0 发版）**
- 起因：agent 经 MCP todo_edit 改待办——提案写成功、弹窗链也触发，但模型日期语义错误（说 12-12 提案落 12-11）+ 提案裁决链体感=「控制失败」。用户路线裁决：内置接口全走 CLI + **内置九模块 MCP 删除、只保留用户自定义 MCP**（批注终裁）+ 写入直接生效。需求单 [requirements/20261211-cli-route.md](../requirements/20261211-cli-route.md)
- 已完成：①goodybox-cli.exe（子命令=工具名去前缀，--json 透传 runDomainTool 单表注册表零重写；`tools` 子命令列 schema+enabled；逐工具门禁 Settings::cliToolEnabled——设置页停用即拒）②todo 四工具直写 tasks.json+calendar.dirty（TodoProposal 收编为直写语义单元：applyTodoProposal 保留、文件协议函数删除；**todo_edit 新增 new_date 跨日改期**；todo_add 摘 ai 强制打标）③提案裁决链退役：MainWindow watcher/TodoProposalDialog/ExternalSyncWatcher 信号/相关测试全拆 ④九个 goodybox_mcp_*.exe 目标删除（goodybox_mcpserver 库保留=CLI 逻辑源；McpModules 精简为模块目录+旧名归一）⑤内部工具设置页（仿 MCP 卡片模式：九模块卡+逐工具开关，自有持久化即写即生效）⑥GahModule 注入 GOODYBOX_CLI + GAH_HOME/skills/goodybox-cli/SKILL.md 种子（仅缺才建）⑦AgentHarness 三段定时任务提示词 + gah prompt.ts/agents-seed.ts 全改 CLI 口径
- 验证：build 全量 0 代码警告；ctest **149 绿**；gah vitest **235 绿**（代理改造−6+3 用例）+ tsc 干净；CLI 端到端冒烟（add→list→delete 临时库 + 生产库 todo_list 只读）
- 待用户：①真机验收——对话里让 AI 改待办（如「把提交MathCup 改到 12-12 08:00」），应 shell 调 CLI 直写、日历实时刷新、全程无弹窗 ②设置→内部工具过一遍 31 件开关 ③工作树未提交待令
- 关键上下文：CLI 与桌面互斥靠 calendar.dirty/settings.dirty 协议（面板 reloadSettings 重读 tasks.json——直写实时生效通道）；tasks.json 全局路径无重定向（`--data-root` 只重定向 dirty 文件，测试隔离走 CalendarSettings::setDataDirOverride）；QToolTip/内部工具门禁都读 exe 同目录 GoodyBox.ini；ⓘ 图标紧贴标题（T-137b 批注修复随批）
- 踩坑：CLI 直写首版 move 分支漏 `store.set(p.date, items)`（takeAt 只改本地副本，源条目不消失=测试当场抓住）；GahModule cmd start 引号转义静默失败（直启后台解决）
