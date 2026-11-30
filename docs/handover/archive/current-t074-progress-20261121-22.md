# T-074 当前任务进度块（2026-11-21 ~ 11-22，原文剪切自 handover.md 当前任务区）

> 归档于 2026-11-28（/optimize 批 10 存量迁移，主档超预算机械搬移）。
> 状态指针：T-074 全批次已落码+提交，验收手册 docs/20261122-t074-m3-acceptance.md 待用户真机验收；
> 窗口形态以 T-078 后为准（唤起官方桌面端，非内置 DshWindow）。相关坑：P-072/P-073/P-074/P-075。

**T-074 DeepSeek Harness 全量照搬——dsh 原样移植 + C++ 壳（M1 融合批落码待目测，2026-11-21）**：
- 用户拍板：界面/内核/插件架构全量照搬 dsh 且**跟随上游更新**（批注锁定「原样移植+
  给他套个壳」，不做内核语义重写）；全系统插件化=「桌面端智能管家，其余皆插件」；
  界面载体 WebView2 嵌真 dsh 前端；**管家职责收敛**（2026-11-21 三拍板）：日报/月报
  →dsh 原生定时任务（C++ 聚合器留作 MCP 工具后端、定时触发撤）、旧记忆→整理并入
  dsh 全局指令（一次性迁移）、窗口→原生标题栏+sidecar 常驻（PopTools 开着就在后台，
  弹出即用无"点了才启动"，PoC 包装边框撤掉）；API Key 由用户提供，写入本机
  PopTools.ini [dsh]（DshRuntime 经启动环境注入 DEEPSEEK_API_KEY——dsh 官方
  sidecar 供 Key 路径），不入仓库
- M0 三文档落盘：需求单 requirements/20261121-dsh-full-port.md + 盘点报告
  docs/design/20261121-dsh-inventory-report.md（96 万行/190 包/Cordis 2.9k/事件词表
  63 型/session-controller API 全列）+ 蓝图 docs/design/20261121-dsh-port-blueprint.md
- **定案**：sidecar 原样移植——dsh 自家桌面形态就是 Electron 壳跑 `dsh web` profile，
  PopTools 用 Qt 壳等价替换：npm @deepseek-ai/dsh（Node>=24.9 sidecar）+ WebView2
  加载 localhost:3080；桥接面唯一=MCP 能力桥/进程生命周期/展示路由；分期 M1 壳与
  运行时→M2 MCP 能力桥→M3 产品融合→M4 全系统插件化；回退=核心契约层五件套
  C++ 语义移植（报告 f 节矩阵，≈1.5-2 万行）
- **M1 已落码+提交（eb7034d，2026-11-21）**：install_webview2.py（NuGet 1.0.4370.26）+
  install_dsh.py（Node v24.22.3 + dsh 0.2.2-rc.5 1.3G；全局 .npmrc 旧代理端口 7897 经
  CLI 旗标覆盖——npm 优先级 CLI>env>user npmrc）+ src/ui/dsh（WebView2Host：
  QLibrary 动态解析 loader + DshRuntime：QProcess 托管 `node bin.js web --no-open`，
  stdout 解析「dsh web: <url>」启动行即进程级 token 登录态）+ dsh_poc 验证窗
- **M1 融合批已落码（21:40，未提交）**：①新 DshWindow（原生标题栏+WebView2 填满+
  状态覆盖层，关闭=hide 回后台不杀服务，几何记忆 dsh/windowGeometry）常驻语义=
  GoodyModule init 即 configure+start（PopTools 存续期 sidecar 一直在）+ WebView2Host
  增 initialize() 预热②GoodyModule 切路由：openChat/悬浮球/热键/设置页全走 DshWindow，
  呼吸光效=sidecar Starting 态；旧 GoodyWindow 回合链保留编译但 m_window 恒空（域删除
  与测试手术下批）；DailyRecordJob/MonthlyRecordJob 保留为工具后端，心跳/22:00/启动
  补账撤（goodySummariesChanged 心跳信号不再发）③设置页 Goody 组清到最小（悬浮球+
  打开入口，模型/权限/总结交 dsh 自身设置页；commitSettings/instantControls 同步收窄，
  Settings 新增 dshApiKey/dshWindowGeometry）④CMake：poptools_ui_dsh 正式入 ui 聚合
  （poptools_core PUBLIC）+goody 模块链接+PopTools POST_BUILD 部署 WebView2Loader.dll，
  dsh_poc 留根 CMake gated
- 侧车冒烟通过：`--dump-config` 出装配树；真启动 stdout 单行出 URL；DSH_HOME 指向
  %LOCALAPPDATA%/PopTools/dsh-home 生效；融合批构建 0 编译警告+ctest 99 绿；新版
  已拉起（node.exe 常驻实证）待目测：悬浮球/Ctrl+Alt+G → dsh 窗直达 → 真对话
- 坑（当场修）：SDK 10 的 interface 宏在 combaseapi.h 被 WIN32_LEAN_AND_MEAN 排除
  → 显式 include objbase.h；ICoreWebView2 取 URI 是 get_Source 非 get_Uri；
  npm 全局 .npmrc 旧端口压过环境变量
- 黑框根修（P-072）：隐藏期预建原生子窗 Qt 永不同步几何/可见性——WebView2 原生
  初始化推迟到首次 openWindow 后（openWindow show→initialize；showEvent 补
  applyBounds；controller put_IsVisible(TRUE)）；嵌入层文件级调试日志暂留
  （%LOCALAPPDATA%/PopTools/webview2_debug.log）；日志实证 rc=1080×720
  visible=yes + dsh 页导航完成，构建 0 编译警告
- **删除批已收口（bc9abb9 融合批用户目测通过后 → 8270ab3）**：src/core/assistant 全域
  退役（15 类）+ ui/goody 六件退役（悬浮球保留）+ ToolRegistry 共享链拆除
  （AppServices/MainWindow/Capture、PinModule 贡献块）+ GoodyModule 瘦身 984→178 行
  （DshWindow/悬浮球/热键/日历摘要槽四件事）+ Settings 废弃键拆除（热键/悬浮球键保留）
  + domain_tests 3688→1770 行（45 用例随域删，52 用例全绿，残留审计 src+tests 零命中）
- **记忆迁移完成**：旧记忆目录为空（MemoryStore 建成未积累，零损失）；
  dsh-home/AGENTS.md 已写入管家人格基线（dsh 原生 agent-instructions 机制=
  DSH_HOME/AGENTS.md，盘点报告 c 节），dsh 对话自带人设
- **M2 能力桥已收口（ca05a55，端到端实证）**：src/mcpserver（McpTools 纯函数库
  可单测 + MCP stdio 协议 exe）——工具六件：activity_daily（五流读取+白名单防
  穿越）/ write·read_daily_digest（goody/daily 约定路径）/ write·read_monthly_digest /
  capture_screenshot（虚拟桌面拼图）/ ocr_image（RapidOcrService 异步 120s）；
  dsh 接入=profiles/web/cordis.patch.yml 注入 mcp-manager 条目（stdio eager）+
  AGENTS.md 日报/月报工作流指令；domain_tests +2 用例=54 全绿；协议管道冒烟+
  端到端（node→mcp-manager→子进程存活）双实证
- 坑：P-073（dsh-home 双层路径漏算，P-067 同款——调试 home 与产品 home 分叉，
  配置不生效；孤儿测试 home 已清，教训：dsh-home 调试一律走产品
  AppLocalDataLocation=PopTools/PopTools 双层口径）
- **M2.5 全功能交底已收口（595aa07，2026-11-22）**：McpToolsDomain 域工具 16 件
  （日历日程读写+五项显示设置 / 活动监控设置 / 收纳盒 catalog+add+remove /
  翻译 translate_text / system_info+settings / digest_list+digest_search 上下文
  管理），tools/list 合并=22 工具清单；跨进程生效协议 ExternalSyncWatcher
  （dirty 标记读后即删：settings→syncExternal+广播、calendar→宿主重载、box→广播）
  + mcp.heartbeat 心跳→悬浮球呼吸（10s 无心跳回静默）；单实例命名互斥体
  （3080 EADDRINUSE 风险收口）；webview2 hostLog no-op（调试撤离）；AGENTS.md
  全功能指引+上下文纪律（先索引后取文，禁止整批读入；AI 可自维护月报头部索引）
- 待办（M3 产品融合）：①打包形态决策（见下方决策点）②收纳盒实时重载（v1 经
  设置变更兜底）③BoxModule 域深度工具（文件整理执行面）④截图历史目录管理
  （用户构想：近几天截图按层级组织 + AI 读图标注 + 定时清理）⑤日程编辑器/
  日历面板随 dsh 化的后续融合方向
- **打包形态决策点（待用户拍板）**：dsh 运行时 node(37MB zip)+dsh 包(1.3GB
  node_modules)+WebView2Loader——安装包整含则体积 >1.5GB 不现实；候选方案
  ①安装器首启下载（Inno [Code] 或首启检测缺失 → 引导下载器）②便携 zip 随
  附 install_dsh.py ③dsh 精简裁剪（去掉 experimental/未用包降体积）。当前
  源码树形态已可用（install_dsh.py + tools/ 定位健壮），iss 未注入 dsh 件
- **M3 融合收口（03ab228，2026-11-22）**：①安装器联网装 dsh（用户拍板）——iss
  [Code] ssInstall 时 WebView2 检测补装 + dsh 运行时下载解压（PowerShell 系统
  自带能力，失败不阻断）；pack_dsh_runtime.py 打包 tools/→Release 资产 zip；
  ISCC 编译验证通过 ②截图历史层（用户构想落地）——PinWindow saveHistoryCopy
  （张贴始终存副本 captures/年-月/，与 pinSaveDir 语义解耦）+ CaptureHistoryJob
  （15min 一轮：未标注图→RapidOCR→.label.json 侧车本地零 token；30 天保留期
  清理）+ MCP capture_history_list/search（OCR 文本检索）③收纳盒实时重载——
  BoxModule 转 QObject + box.dirty→reloadCatalog（MCP agent 整理桌面免重启）
- 待验收清单（用户）：①dsh 对话「我今天干了什么」（activity 工具）②「把今天的
  日报写一下」→ 日历日期链接 → notepad 弹日报（digest 工具+日历链路）③「把日历
  的农历关掉」（settings_set+dirty 协议即时生效）④「帮我整理桌面文件夹」（box
  工具+实时重载）⑤截图历史：贴几张图 → 等 OCR 标注 → 问「最近截了哪些图」⑥
  「每天 22 点写日报」schedule 定时（dsh 原生）⑦悬浮球呼吸随 agent 工具调用
- 红线：禁经桥接面改 dsh 内部/禁 fork dsh 修补（上游 issue 走上游）；
  extensions/cordis-runner（模型自改插件树 RCE 面）不启用
- **收口自证批（01:15，2026-11-22，a6e2a59）**：提交态复验全绿（防 P-070）+ MCP
  tools/list 实测 **25 件**（旧口径 22 件=M2.5 时刻，M3 +2、本次补 ocr_image +1）
  + 只读冒烟 13/13 + 截图历史层自证 6/6（模拟落盘→list/search 契约全对→清理）
  + 安装器 [Code] 对齐走查无缺口（zip 布局/标记口径/toolsDir 双形态/WebView2
  GUID）；双缺陷根修：ocr_image 漏注册（分发有、描述符无）+ box_catalog_get
  悬垂 UAF（内联 load().boxes() 遍历临时对象，P-074）。**验收手册
  [docs/20261122-t074-m3-acceptance.md](docs/20261122-t074-m3-acceptance.md)
  已备（7 项 step-by-step + 发版纪律备注）——待用户按手册真机验收后结算**
