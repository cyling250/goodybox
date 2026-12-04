# 项目交接文档

> 本文档由 AI 维护，用于任务交接。主档 ≤ 500 行，旧条目见 docs/handover/archive/（按编号按需检索，不通读）。
> 最后更新：2026-12-04 21:0x（**T-122 AI 待办标记与提案裁决**：todo_add 强制 ai 标记（日历/面板/搜索/提醒全滤，用户不可见）；todo 四改类工具改提案制（reason 必填→提案文件→桌面弹窗逐条裁决【认可/继续保留/其他提示】）；kTodoPrompt 重写（去宁少勿滥倾向+防幻觉复核+判断用户完成）；批三侧栏两修（悬停压条 z-index+差异化 margin）同批生效） · Agent_20261203163000

> 前次：2026-12-04 17:4x（**T-120 网页侧边栏+MCP 九模块拆分**：网页三分区侧边栏（工作区/扩展/设置）+弹性侧划线（网页与原生设置双端同物理参数）；智能体设置/模型 API 全量迁网页（config.json provider 节唯一真源+侧车内热生效），原生智能体页变跳转卡；内置 MCP 真拆 9 个模块 exe（31 件工具分域，改名 5 件别名兼容）；MCP 页模块卡片分组+用户自定义 server 管理；「打开文件夹」bug 根修（内置去按钮，自定义开命令目录） · Agent_20261203163000）

> 前次：2026-12-04 15:3x（**T-119 验收反馈批二**：GLM 401 根修——智能体页设置联动 GAH config.json 重写+侧车热重启（生产已收敛 glm）；设置对话框非模态化；监控卡顿红线检查合规+探针取证方案；T-118 简介块内滚动/视口裁剪/反装配闸均生效）

> 前次：2026-12-04 11:2x（**T-118 代办卡片简介块内滚动补全**：展开简介超 4 行可滚轮块内滚动至完整；T-116 九条反馈批/T-115 七栏目重构/T-114 时间线 DB 化均已生产生效）

## 项目快照

> 维护智能体：Agent_20261116165900

- **项目名称**：GoodyBox（T-086 定名；前身线：MySnipaste → Snipaste → GoodyBox；T-101 全库与数据身份统一洗名）
- **一句话描述**：Windows 全局实用小工具箱（常驻托盘、热键唤起、功能模块可拔插）——当前内置区域截图 + 本地离线 OCR（RapidOCR）+ 大模型翻译（OpenAI 兼容 / Anthropic 双协议）+ 贴图 + 活动监控（键入/时间线/OCR 快照本地日志）+ GAH 自研智能体管家（T-108：always-on 侧车 + 侧边栏网页（T-120 三分区）+ MCP 九模块 31 件域工具）+ 桌面日历与代办提醒（T-054/T-088，照搬 E:\rlqd 注入机制）+ 收纳盒（桌面图标整理）+ 全盘文件秒搜（T-093，Everything 式 Alt+Q），持续新增小工具
- **开源协议**：GPL-3.0（2026-09-02 由 Apache-2.0 变更；衍生作品必须同协议开源，闭源商用不被允许）
- **当前版本**：0.6.0。版本号在**两处**需同步改：`CMakeLists.txt` 的 `project(... VERSION ...)`（经编译定义 `GOODYBOX_VERSION` 供托盘「关于」与更新检查取用）与 `packaging/GoodyBox.iss` 的 `#define MyAppVersion`
- **技术栈**：
  - C++17，代码统一在 `goodybox` 命名空间
  - Qt 6.8.3 LTS（LGPL 动态链接，本地免安装套件 `tools/qt/6.8.3/msvc2022_64`，不依赖全局 Qt）
  - CMake + MSVC（VS 2022，VS 2026 亦可，见坑 P-001）
  - OCR：RapidOCR-json v1.1.0（onnxruntime 静态单文件 16.8MB，hiroi-sora；QProcess 常驻子进程管道模式：stdin 发图片路径 JSON，stdout 读结果；协议与原 PaddleOCR-json 同构；简中配置启动（det v3/cls v3/rec v4 + dict_chinese，T-047 起 rec 切 v4——A/B 实测小字 CER 减半）；中/英模型随包，cht/japan/korean/cyrillic 四套未使用的 rec 已由 install_rapidocr.py 幂等裁剪（T-041，恢复 = 移除 TRIM_REC_MODELS 表重跑）；引擎 53MB 见 tools/rapidocr，空闲 3 分钟自动回收）
  - 翻译：大模型 API 双协议（设置 `translate/apiFormat`）——OpenAI 兼容 `/chat/completions` + Bearer（默认 DeepSeek，可换 Ollama 等）与 Anthropic `/v1/messages` + `x-api-key`（DeepSeek 兼容端点 / 官方 Claude）；`QNetworkAccessManager` 实现；请求显式关闭思考模式（`thinking` 字段，端点不支持时 400/422 降级重发），响应做 `<think>` 兜底清洗；提示词注入用户配置的翻译领域与专有名词术语表
  - 窗口/控件识别：Win32 窗口枚举（user32 + dwmapi）+ Windows UI Automation（UIA 控件树，系统组件无第三方依赖），实现见 `core/capture/SmartRectDetector`
  - 热键：Win32 `RegisterHotKey`（user32），经 `core/hotkey/GlobalHotKey` 封装（nativeEventFilter）
  - 设置持久化：QSettings 写 exe 同目录 `GoodyBox.ini`，单例 `core/settings/Settings`
- **架构概览**（分层 + 功能模块化：core 与 ui 各为静态库（ui 内按功能分库），依赖方向 ui → core；app 可执行承载组合根与功能模块）：
  - **功能模块**（`app/IFeatureModule` + `FeatureRegistry` + `AppServices`）：截图 CaptureModule / 贴图 PinModule / 划词翻译 SelectionTranslateModule / 活动监控 ActivityMonitorModule / dsh 后台服务 DshModule / GAH 智能体宿主 GahModule（T-108：拉起/保活自研侧车 gah/）/ agent 收件表 AgentInboxModule（T-108 M2：手动指令卡/排空/死信）/ agent 发件箱 AgentOutboxModule（T-108 M2：outbox watcher/节流）/ 桌面日历 CalendarModule / 收纳盒 BoxModule / 全盘秒搜 SearchModule（T-093）十一个自包含模块（`app/modules/`），各自注册热键、管理自己的窗口/钩子/事件过滤器（托盘菜单由组合根收口为设置/关于/退出）；MainWindow 是组合根（托盘 + 服务装配 + 模块注册 + 设置/关于/退出）。模块间互不 include，跨模块交互经 AppServices 能力槽（`captureActive`/`captureIntercept`/`lastCaptureRect`）与共享服务槽（`ocr`）；跨进程生效经 ExternalSyncWatcher dirty 协议（settings/calendar/box）；设置保存后组合根经 `AppServices::settingsChanged` 信号广播，有缓存外观的模块各自重应用。**拔插功能 = 组合根删一处 add() + CMake 删一个目标**；数据路径唯一出口 `core/paths/Paths`（P1-1，收口不改值：calendar/box 维持单层 env 口径），dsh 集成预置（patch/人格/工作区/调度）自包含 `app/modules/dsh/DshProvision`（P1-2：模板唯一归属 + 预置 JSON 纯函数可单测）
  - `app/MainWindow`（QObject，非窗体）＝应用控制器：系统托盘 + 模块装配
  - 截图主流程：`CaptureWindow`（全屏画布式编辑，内部按控制器拆分：SelectionController / AnnotationEditor / ToolDrawingController / TextEditingController / OcrController / OutputController）→ OutputController 产出到剪贴板/异步保存（编码落盘走线程池，会话指纹守卫）→ PinWindow 贴图（构造注入应用级共享 `RapidOcrService`，OCR 子进程全局唯一；OCR 面板/动效经 `OcrHostCallbacks` 窄接口注入 OcrController，CaptureContext 保持纯画布/选区共享态）
  - OCR 流程：OcrController → `RapidOcrService`（子进程）→ 识别文本以文本框覆盖画布，或打开 `OcrPanel` 文字栏；T-047 起监控快照取文升级——`UiaTextReader`（STA worker UIA：TextPattern→ValuePattern、IsPassword 判密、进程对号防串窗）为主路记 source:"uia"，截图+RapidOCR 兜底记 source:"ocr"（uia/ocr 双基线隔离）；`ClipboardListener` 增 clipboard.jsonl 流（300ms 防抖/OwnWriteGuard 自写排除/高熵打码/前 64KB 哈希去重）
  - 翻译流程：`Translator`（大模型 API，提示词=基础指令+领域/术语表；CaptureWindow 内嵌一例服务截图翻译，SelectionTranslateModule 内一例服务划词卡片，各自单消费者）→ OcrPanel（截图翻译）或 `TranslateCard`（划词翻译卡片，全局仅一张）；`SelectionTranslator` 负责模拟 Ctrl+C 抓取选中文本；目标语言在两处入口共享并持久化（`translate/targetLang`），切换即记忆；源语言不记忆，每次新任务重置为自动检测；语言显示名↔代码映射统一在 `core/translation/Languages.h`
  - GAH 流程（T-108，M3 起 DSH 已退役）：GahModule 宿主——系统 node（≥24）拉起 gah/ 侧车（GAH_HOME=%LOCALAPPDATA%/GoodyBox/gah 独立家），stdout 捕获「gah gateway: <url>?token=」行，60s 看门狗+pidfile 孤儿收口；**凭据经环境变量注入不落盘**（DEEPSEEK/GLM 双名同值=translate/apiKey，用户决议同源）；**Ctrl+G 唤起三视图**（对话/动态/任务，浏览器），Ctrl+Alt+G 手动指令卡派活；agent 收件表（%LOCALAPPDATA%/GoodyBox/agent/inbox.json）60s 排空批≤4 投网关 /wake，失败退避 1m/5m/15m 三次进死信→托盘角标（D3）；发件箱 watcher（gah outbox/→防抖→安静时段+日上限节流→托盘气泡→sent/ 台账）；**三件套 GoodyBox 定时器接管**（每小时记录归纳/每日月报探查/每小时待办管理，判定纯函数agentharness::dueScheduledTasks，lastFired 持久 bookmarks 防重跑，prompt 模板唯一归属 AgentInboxModule常量区）；agent 经 goodybox_mcp_<模块>.exe 九件套（T-120 拆分，GAH McpHub 按模块拉起，31 件域工具）写 digest 约定路径，桌面日历消费链不变；DSH 残留进程启动 5s 后台 sweep 清场（@deepseek-ai 标记认亲，已实测零残留）
  - 标注数据模型与渲染在 `core/annotation`（AnnotationCanvas / AnnotationItem / AnnotationPainter），UI 工具在 `ui/capture/tools`（ToolBase + ToolFactory + 各工具类）
- **目录含义**：
  - `src/main.cpp` — 程序入口
  - `src/app/` — 应用外壳（组合根）：MainWindow（托盘 + 模块装配）+ `IFeatureModule`/`FeatureRegistry`/`AppServices` 基础设施；CMake 目标：`goodybox_app_infra`（基础设施，可执行与测试共链）+ `goodybox_module_<id>`（每功能模块一个静态库，含其界面库）+ 聚合 `goodybox_modules`（T-036 起「拔插=删一个目标」字面成立）
  - `src/app/modules/` — 功能模块（capture 截图 / pin 贴图 / selectionTranslate 划词翻译 / activitymonitor 活动监控 / dsh 后台服务 / calendar 桌面日历 / box 收纳盒 / search 全盘秒搜 T-093），各自自包含
  - `src/core/` — 核心域静态库 `goodybox_core`（annotation 标注模型与渲染、box 收纳盒域、calendar 桌面日历域（农历/节气/节日、布局命中、任务与设置 JSON 存储，T-054；**代办提醒调度纯逻辑 TodoScheduler，T-088**）、capture 多屏捕获与窗口检测、hotkey 全局热键与全局鼠标钩子、monitor 活动监控（键盘钩子/文本镜像/输入状态机/前台跟踪/OCR 快照管线/UIA 取文与剪贴板流/JSONL 存储，T-045/T-047/T-066）、ocr OCR 服务、paths 路径单一出口（P1-1）、**search 全盘秒搜域（T-093：FileIndex 内存索引/SearchQuery 解析与纯匹配/UsnJournal $MFT 直读+USN 增量/SearchEngine worker 引擎/SnapshotSearcher MCP 免线程查询器）**、settings 设置、translation 翻译与划词翻译、update 自动更新（Release 检查/下载器/静默装编排，T-077））；旧 assistant Goody 助手域已随 T-074 删除批退役
  - `src/ui/` — 界面层按功能分库：`goodybox_ui_theming`（T-069 Fluent token 底座：FluentTokens/fluentTheme 明暗双套+通用 QSS 生成器+applyFluentWindowChrome，**全部 UI 配色唯一来源**，新窗口接法见 FluentTheme.h 头注释）/ `goodybox_ui_capture`（截图画布+工具栏+OCR 面板）/ `goodybox_ui_pin`（贴图窗口）/ `goodybox_ui_translate`（划词翻译卡片）/ `goodybox_ui_settings`（设置对话框：T-069 起左导航+SettingCard 分组卡片+ToggleSwitch，即时生效），`goodybox_ui_dsh`（T-083 安装向导 DshSetupWizard；悬浮球三件已退役，库名沿用）/ `goodybox_ui_calendar`（桌面日历：共享内存画布/渲染器/宿主控制器/**代办面板 CalendarTodoPanel + 提醒弹窗 TodoAlertDialog**，T-054/T-088）/ `goodybox_ui_box`（收纳盒：BoxPanel/渲染器/调整覆盖层）/ `goodybox_ui_search`（T-093 全盘秒搜：Spotlight 迷你搜索框 SearchWindow，引擎在 core/search）/ `goodybox_ui_shared`（DesktopSurfaceHost 贴壁纸表面宿主等；DesktopStack Z 序协调器已随球退役），聚合为 INTERFACE 目标 `goodybox_ui`
  - `src/mcpserver/` — GoodyBox MCP 能力桥（T-074 建，**T-120 域拆分**）：9 个模块 stdio server exe `goodybox_mcp_<模块>`（calendar日历5/todo代办5/activity活动3/box收纳盒3/translate翻译1/system系统3/capture截图识别4/search秒搜1/digest摘要6，共 31 件，前缀钉 `goodybox_*`，见移交备忘⑦；改名 5 件走 mcpNormalizeToolName 别名兼容）；工具本体在 `goodybox_mcpserver` 静态库（McpTools 纯函数 + McpToolsDomain 单表注册表 + McpModules 模块目录与公共泵，归属按名前缀派生），薄入口 module_main.cpp 经 GOODYBOX_MCP_MODULE 宏注入模块 id；由 GAH McpHub 经 stdio 按模块拉起
  - `src/hook/` — 桌面日历 Explorer 注入 DLL 源码 `calendar_hook.cpp`（纯 Win32，CMake 目标 `goodybox_calendar_hook` → `GoodyBoxCalendarHook.dll` 与 exe 同目录，T-054）
  - `tests/` — QtTest 域逻辑单元测试（ctest 运行，`SNIPASTE_BUILD_TESTS` 默认 ON；116 用例含 agent 收件表纯函数四组 + T-120 MCP 模块目录组）
  - `src/resources/` — qrc 资源与图标：`app_icon.svg` 为应用图标源文件（「破框而出」设计，托盘/窗口图标直接引用，见 T-026）；`icons/` 为 24×24 工具条线性图标（svg）
  - `scripts/` — 第三方依赖一键下载脚本（install_qt.py / install_rapidocr.py / install_zxing.py / **install_dsh.py（T-104：Node 24 + @deepseek-ai/dsh CLI，网页 DSH 运行时）** / install_webview2.py / pack_dsh_runtime.py；install_paddleocr.py 为旧引擎遗留备查），走本机代理 `127.0.0.1:17890`
  - `gah/` — GAH 智能体内核（T-108：Node/TS 零运行时依赖，Node≥24 原生跑 TS；provider/loop/tools(围栏+ask_user+schedule_wake)/mcp(McpHub 多 server + 九模块目录镜像 + 31 件域工具)/session/gateway(chat·task·question·wake·feed·events·provider·mcp CRUD)/compaction/skills/prompt 分层 + web/ 侧边栏单页（T-120 三分区+弹性侧划线+智能体设置页）+ vitest 106 用例；家目录 %LOCALAPPDATA%/GoodyBox/gah；模型 API 真源=家目录 config.json provider 节（T-120 网页唯一编辑口，env 兜底））
  - `tools/` — 第三方绿色套件（qt / rapidocr / zxing / **node（T-104 网页 DSH 的 Node 24 运行时）** / **dsh（T-104 @deepseek-ai/dsh CLI 包树，profiles junction 源）**），不入库，由脚本生成
  - `packaging/` — Inno Setup 6 安装包脚本 `GoodyBox.iss`（T-086 改名；AppId 沿用发版历史 GUID 保证升级链连续），打包源为 `build/Release` 整目录，`Excludes` **逗号**分隔排除单测程序与开发/运行残留（`GoodyBox.ini` 含 API Key 严禁入包、webview2-data、tempGoodyBox、crash、`*.pdb`、调试日志、dsh_poc.exe；T-080 收口，P-078/P-079）；`GoodyBox.ico` 不再手工维护，由 `scripts/make_ico.py` 从 app_icon.svg 生成（Edge 渲染 512 主图 → Pillow 合成 7 帧，见 T-026）
  - `dist/` — 安装包输出（已忽略；仅保留最新一个安装包，发新包后删旧包；本机现存旧品牌包 `GoodyBox-Setup-0.5.1-20261119_1618.exe`；v0.6.0 安装包本机与线上均已无——旧仓 Release 已随删仓消失，待重建后重出包）
  - `temp_scripts/` — 一次性脚本与中间产物（不入库）
  - `build/` — CMake 构建输出（已忽略；`build/Release/` 有完整可运行产物，含 Qt 运行库、rapidocr/ 引擎、`goodybox_mcp_server.exe`）
- **性能红线（新增功能必查——本项目「卡」的根源是踩主线程红线，不是功能数量；基线实测：启动 54~66ms、主进程 ~35MB、OCR 子进程 ~775MB 懒启动 + 3 分钟空闲自动回收）**：
  1. GUI 线程红线：跨进程枚举（UIA/Win32 树）、网络、磁盘 IO、大图缩放/编码**禁入主线程**。线程化警惕 moveToThread 对带 parent 对象**静默失败**（P-025），线程化后必须验证确实在别的线程执行
  2. 全局钩子按需装卸：WH_MOUSE_LL 等系统级钩子禁止常驻，用完即卸（先例：GlobalMouseHook 仅卡片显示期间安装）。**豁免条款（T-045，用户 2026-11-09 批准）**：活动监控开启期间 WH_KEYBOARD_LL / 共享 WH_MOUSE_LL 允许常驻——前提：钩子回调零耗时只做入队；打码判定/文本翻译/磁盘写/OCR 全部在事件循环或 worker；设置关闭时立即完全卸载
  3. 共享服务回包必须带归属防护：多消费者共享单例（OCR 服务）时，回包处理前校验请求归属（先例：OcrController::m_ocrPending + PinModule SingleShotConnection）
  4. 覆盖层绘制必须脏矩形：paintEvent 新增动态元素一律 update(新旧矩形并集)，禁止全屏 update()（先例：取色卡片/扫描线/智能高亮）
  5. 重资源用完即释放：会话级大缓冲退出即清空（先例：m_baseScaled）；子进程类资源空闲自动回收（先例：PaddleOcrService 3 分钟回收）
  6. 模块 init 只装配：重资源懒加载，启动路径禁网络/磁盘重 IO
- **常用命令**：
  - 安装依赖（新机器必做，需代理）：`python scripts/install_qt.py`、`python scripts/install_rapidocr.py`、`python scripts/install_zxing.py`（**代理端口实测已变：现监听 127.0.0.1:17890**（2026-11-16 实测，GitHub API 200；AGENTS.md 记的 7897 已失效，开机后先测端口再走代理））
  - 配置：`cmake -S . -B build -G "Visual Studio 18 2026" -A x64`（本机 VS 2026，见坑 P-013；换生成器前必须删除 build/）
  - 构建：`cmake --build build --config Release`（POST_BUILD 自动 windeployqt / 剔 D3D 三件 / 部署 VC 运行库 / 拷 rapidocr/。**构建前先结束 GoodyBox.exe 与 RapidOCR-json.exe 两个进程**，见坑 P-008；GoodyBox 须走托盘优雅退出、勿 `taskkill /F`——强杀会让钩子 DLL 成孤儿，数分钟后可致 explorer 闪退，见 P-080；**dsh 官方桌面端在跑时 mcp_server exe 被其 mcp-manager 占锁（P-075/P-081），验证走旁路目录 `build-check`（已 .gitignore，可增量复用）**）
  - 测试：`ctest -C Release --test-dir build --output-on-failure`（120 用例（T-108 M2 起：89+T-105/106 的 27+agent 收件表纯函数四组）：域逻辑 QtTest——标注画板/日历农历与布局与存储与**代办调度与三色状态**/监控镜像与状态机/上屏 diff/翻译 think 清洗/更新版本比较/截图历史过期与标注/日历损坏档自愈/**MCP 代办五工具**/MCP 入参校验/默认文件名/路径出口/预置 JSON 纯函数/**托管三件套注入与开关同步**/托管任务升级/**全盘秒搜四用例（T-093：查询解析/索引快照往返/纯匹配/MCP 工具）**等，全清单见 tests/domain_tests.cpp 用例名；**跑前先查 GetAsyncKeyState 无 Ctrl/Alt 残留**，见 P-046）
  - 运行：`build/Release/GoodyBox.exe`
  - 调试退出（T-108，优雅、与托盘「退出」同链）：`build/Release/GoodyBox.exe --quit`（/quit 同认；taskkill 强杀仍是红线 P-080）
  - 性能基线：`python scripts/perf_baseline.py`（启动耗时+内存采样，追加 temp_scripts/out/perf_baseline.jsonl；发版前跑一次对照历史）
  - 打包：`"D:\Inno Setup 6\ISCC.exe" packaging\GoodyBox.iss`（ISCC 6.7.3；输出 `dist/GoodyBox-Setup-<版本>.exe`）
  - Python 环境：项目根 `.venv`（Python 3.12，uv 管理；C 机（现托管机）Git Bash 的 uv/cmake 已在 PATH，python 用 `uv run`；11-30 旧机记录 Git Bash 无全局 python，兜底绝对路径 `D:\CMake\bin`、`D:\uv` 或临时 PATH）
  - UI 实拍冒烟脚本：`temp_scripts/script_ui_review_20261101.py`（模拟 F1 + 拖选区 + ESC，存 out/*.png）
- **当前状态**：远程 = `cyling250/goodybox`（2026-11-30 改名收尾接线，master+8 tags 已推；旧仓 cyling250/goodybox 已删，**v0.6.0 Release 随之消失、新仓暂无 Release**——UpdateChecker 指向新仓，0.5.1 装机用户收不到更新提示，重出包待用户决策）；T-078 M2 安装器编排已被 T-083 应用内安装向导替代（不再做）；**/optimize 全域优化已提交**（T-082，10 批，f5c47de；界面改动与两条异步路径待真机验证；台账 [docs/optimization/ledger.md](../optimization/ledger.md)）；**架构改造 Phase 1+2 已落地**（T-084/T-085，2026-11-30：计划评审修订 5bcdf7e + T-083 免验收 ff6f490 + 31ff32c/8700898/345c863/dd4f816；Phase 3 bundle 化待动工条件）；**T-088~T-093 已全部提交且本机已拉取**（2026-12-01，日历代办/AI 自动化/排版修/全盘秒搜，旧机产出，ctest 89 全绿）；**T-104 网页版 DSH 已落地**（2026-12-02，commit d640460+01be68e：桌面端退役+会话清隐，~/.dsh 已按授权删除，DSH 全链纳管 tools/+托管家；其两轮接力重链均已被本机 03:00 重链覆盖）**；本机 build/Release = 4c47d13 合并产物（网页版 DSH + 会话清隐 + T-106 运行 #3 全部编入）运行中（12:59:11 relay_t104c 真重链拉起 PID 25824——exe 12:59:04 二进制特征扫描证实会话清隐编入，生产树 ctest Passed；清隐实测生效：每拍 4 个，13:0x 旧投递轮次全部出清、workspace 仅剩本轮 3 个受保护会话；sidecar 孤儿接管 3080 已监听，mcp_server 按需拉起；**12:20 曾误拉 02:29 旧 exe 并抢锁致 t104b LNK1104，见 P-103**）**；无 CI；OCR 引擎缺失时不阻断构建（运行时提示不可用）；诊断探针已门控（`GOODYBOX_PROBE=1` 才装配）

## 历史任务

### T-122 AI 待办标记与提案裁决（承接 T-121 诊断的功能落地）
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户需求+三条批注全落地：①CalendarTaskItem.ai 字段（JSON Ai），todo_add 落盘强制打标，日历渲染/代办面板/内容搜索/提醒扫描四处过滤（AI 待办用户不可见不弹提醒；MCP todo_list 输出 ai 供 agent 自管）②todo 四改类工具提案制（reason 必填缺则 isError 自纠→提案文件 dataRoot/todo-proposals→touch todo-proposal.dirty→watcher 新信号→MainWindow 5s 防抖→TodoProposalDialog 逐条裁决【认可(apply 落盘)/继续保留/其他提示(回注 agent)】；关闭 10 分钟冷却；48h 过期清理）③kTodoPrompt 重写（去宁少勿滥倾向/防幻觉铁律「改后必须 todo_list 复核引用 id」/判断用户已完成提完成提案/用户条目不告而删禁令）④core 新 TodoProposal 协议单实现（两侧共用）；批三侧栏两修同批（悬停压条 z-index+差异化 margin）
- **相关坑**：提案 JSON 定位键与自身 id 同键覆盖（分名 target_id）；提案目录挂 dataRoot 才可测试隔离；lambda 体内禁用 QVERIFY（void-return 展开）｜ 需求：[requirements/20261204-todo-ai-proposal.md](../requirements/20261204-todo-ai-proposal.md) ｜ 细档：[handover/t122_ai待办提案裁决.md](handover/t122_ai待办提案裁决.md)
- **验证**：双树 0 代码警告；ctest **117 全绿**（todo 两用例重写为提案制全流程+新增 ai_invisible：调度跳 ai/提案往返/过期清理）；生产重链重启；真实弹窗待整点任务触发后用户目验

### T-121 待办自动管理「从未写过待办」诊断（三层根因，零代码改动）
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户体感"从没写过/删过待办"取证完毕：链路是活的（51 个任务 12-02 起每小时投递、开关缺省开、监控有原料）；①26 次模型调用直接失败（12-03 十次=P-107 基线带毒 400；12-04 07-15 点=401 key 发散，16 点起根修生效）②成功 25 次 agent 全部只读不动——**全库 `todo_add/complete/edit/delete` 调用数=0**，只有 6 次 `todo_list`，回复一律"已覆盖/无新增有证据"（宁少勿滥纪律+16 条旧档占位）③12-03「新增 3 条」系**幻觉完成**（只改记忆文件就宣称代办已更新，P-112）——当时台账被误导。另发现：tasks.json 现存 16 条全无 id（12-03 时还读到 8 条带 id——档被无 id 档覆盖，来源未定），9 条已过期挂账
- **相关坑**：P-112 ｜ 细档：[handover/t121_待办自动管理诊断.md](handover/t121_待办自动管理诊断.md)
- **验证**：wake.jsonl/gah.db/events/tasks.json 四源交叉取证；候选三动作（清过期档/放宽 prompt 保守度/防幻觉校验）待用户裁决

### T-120 网页侧边栏改版 + 内置 MCP 九模块拆分 + 弹性侧划线双端落地
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户五项裁决落地（真拆多 server/智能体全家桶上网页/内置去打开文件夹按钮/分区导航/弹性侧划线双端）：①web 三分区侧边栏（工作区/扩展/设置）+ 竖直双弹簧弹性侧划线（前沿 300/20 后沿 90/17，WAAPI+rAF 联动，减少动态直落位，脚本失败内容仍可见）；②「智能体设置」页（模型API/思考强度/上下文/提示词合并）——API 真源迁 GAH config.json provider 节（网页唯一编辑口+侧车内热生效+网关测试连接），Settings 读序改 config 优先 INI 兜底，GahModule 首启一次性迁移旧 INI 键、退役 T-119 联动；③内置 MCP 真拆 9 模块 exe（31 件工具分域，改名 5 件别名兼容，OCR 只随 capture，McpToolsDomain 归属按名前缀派生）；④gah McpHub 多 server 对账（config v2：mcp.builtin+servers，旧单 server 读侧迁移；/provider·/mcp/module·/mcp/servers CRUD·open-dir mcp-user 新端点；loop.setTools 工具面热重建）；⑤MCP 页重做（内置模块卡片+用户自定义管理）；⑥原生设置智能体分区改跳转卡（gahOpenView 直达 ?view=agent）+ ElasticNavIndicator Qt 弹性侧划线
- **相关坑**：P-111 ｜ 需求：[requirements/20261204-gah-web-sidebar-mcp-servers.md](../requirements/20261204-gah-web-sidebar-mcp-servers.md) ｜ 细档：[handover/t120_网页侧边栏与MCP拆分.md](handover/t120_网页侧边栏与MCP拆分.md)
- **验证**：vitest 106 绿+typecheck 干净；build-check/build 双树 0 代码警告；ctest 116 全绿（新 mcp_module_split_catalog：9 模块/31 件全集并集/改名别名/抽查）；digest exe 协议冒烟；独立侧车浏览器 E2E（侧边栏结构/9 模块全连接 31 件/智能体页三段/弹性条几何实证/provider 热生效 131072→65536/模块启停 31→30→31）；生产重链+旧 goodybox_mcp_server.exe 已删+应用重启

### T-119 用户验收反馈批二（GLM 401 根修+设置非模态+监控卡顿取证）
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户四条反馈：①**GLM 401 根修**——换 GLM key 后侧车仍持旧 env 打 deepseek 端点（智能体页从没写过 GAH config.json；测试连接走 ini 直测 GLM 成功掩盖了发散）→ GahModule 挂 settingsChanged 联动：translate 组（key/baseURL/model）→ config.json provider 节重写（id 按 baseURL 逐商映射、thinking/contextTokens 保留、仅 OpenAI 兼容格式联动）+侧车热重启 hotRestartSidecar（不撤设置页双槽）；生产 config.json 已收敛为 glm/bigmodel（16:00 整点验证）②④**设置对话框非模态化**——exec() 应用级模态挡全部应用级窗口（收纳盒等不可点）+截图 overlay（Esc 前卡顿）两案同根因；MainWindow 改常驻单例（QPointer+WA_DeleteOnClose，重复打开只前置，防抖冲刷仍走 done）③补**设置联动 3s 去抖**（用户批注「修改即保存」确认即时保存语义——逐字输入连发广播会逐字热重启侧车，去抖合并为停手 3s 后一次）②④代码红线检查全合规（LL 钩子回调只入队/OCR 截图在线程池/UIA 在 STA worker）；探针历史数据（12-02）证实主线程泵停摆最高 909ms 但彼时监控关闭，归因需一次监控开启的 GOODYBOX_PROBE=1 复现；最可能机理=RapidOCR 推理 CPU 尖峰叠加 LL 钩子必经主线程的固有路径，数据到位后再定修法（候选：共享钩子专职线程化/引擎线程上限）
- **相关坑**：无 ｜ 细档：无
- **验证**：build-check 0 警 ctest 绿；生产重链（exe 15:24>源码 15:20，实例 12056+侧车 28656）；config.json 生产收敛实证

### T-118 代办卡片展开简介块内滚动补全（超 4 行文字滚不到底的 bug）+反装配补拉竞态
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户报简介文字过多鼠标滚轮滚不全——根因=展开简介区只是 drawText 进固定 4 行卡体（圆角裁剪裁掉超出部分），块内滚动在 T-100 编辑下沉重构时丢失且 wheelEvent 只滚列表；补 m_descScroll 按条目键的块内偏移（wheel 落在简介视口且内容超高时驱动偏移吃掉滚轮，绘制整体上移+卡体裁剪即视口，mutateItems 时重置）。**追加（用户截图报简介与标题文字重叠）**：偏移上移后需简介视口相交裁剪（IntersectClip）不越标题行。**追加（重链时 --quit 卡死 20 分钟取证）**：反装配中 GahModule 补拉竞态（waitForFinished 派发点复活侧车拖死退出路径）——补 m_shuttingDown 反装配闸（ensureGah 早退）；另修双实例互斥弹窗先于 QApplication 的 qFatal（弹窗改到 app 构造后）；卡死实例已自解/强杀备用未用
- **相关坑**：无 ｜ 细档：无
- **验证**：build-check 0 警 ctest 绿；生产重链（exe 11:30>源码 11:29，实例 19136）；**--quit 一次干净退出=teardown 闸生效实证**

### T-116 用户验收反馈批（溢出 bug+提示词双层+CRON 化三件套+AI 回复文档化+思考强度+对齐/开目录/撤删）
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户九条反馈逐条落地：①**bug 根修**：`#view-chat{display:flex}` 压过 UA 的 `[hidden]`（作者样式>UA 样式）致对话内容溢出到所有栏目——全局 `[hidden]{display:none!important}`；②提示词页改双层（固定人格层只读展示「绝对不可改」+AGENTS.md 个性化层，二者拼接进系统提示）；③内置三件套 **CRON 化**（C++ 五段解析器 cronValid/cronMatches 进 AgentHarness 纯函数、dueScheduledTasks 改分钟桶防重、builtin-overrides.json 换 Cron 键+旧数字键兼容、web 内置区三个 CRON 输入、domain_tests 重写为 CRON 口径+解析器单测）；④AI 回复去气泡化（全宽 markdown 文档流+流式逐 delta 渲染+「管家工作中… N 秒」计时+工具活动条默认折叠）；⑤思考强度适配（config.provider.thinking→glm thinking.type/deepseek reasoner 切模型/openai reasoning_effort+400/422 自动剥离降级+热切换 provider.setThinking+提示词页控件）；⑥MCP/技能行开关对齐（.item-row flex）；⑦技能/MCP 打开文件夹（POST /open-dir→explorer）；⑧上下文管理撤消息删除（只读+注入保留，删除交 always-on 自动压缩）
- **相关坑**：无 ｜ 细档：无
- **验证**：vitest 106 绿+build-check 0 警 ctest 绿（新 CRON 用例组）+scratch 浏览器 E2E（溢出修复/文档流/对齐/双层提示词/CRON 输入保存）+生产重链（exe 18:39>源码 18:33）

### T-115 GAH web 七栏目重构（对话 DSH 风格化 + 删任务页 + 四个管理页）
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户全面口述七栏目需求（邀请指正/追问，选择题被跳过→按推荐项代决四条）：①对话页 DSH 风格（空态时段欢迎词+居中输入框→开聊后下移、气泡、轻量 markdown、run 完成后内联工具活动条）；②收件箱撤运行时面板、顶部加 ask_user 提问卡+task 待确认卡；③删任务页（任务状态机与端点保留——桌面投递链在用）；④上下文管理页（统计/会话消息逐条删/注入/记忆与 spill 文件删——删除复用 appendCompacted 基线机制）；⑤技能页（清单+SKILL.md 全文+逐项开关+刷新；新增只走文件夹复制/对话创建）；⑥MCP 页（工具清单+逐项开关，形态同技能）；⑦个性化提示词页（AGENTS.md 大输入框+保存 32KB 同口径）；开关状态存 GAH_HOME/web-state.json 重启保持，loop 加 toolEnabled 钩子+提示词装配过滤禁用技能；vitest 106 绿+scratch 浏览器 E2E 七栏全过；侧车重启生效（无 C++ 改动，无需重链 exe）
- **相关坑**：无 ｜ 需求：[requirements/20261203-gah-web-v2.md](../requirements/20261203-gah-web-v2.md) ｜ 细档：无

### T-114 工作流时间线全量可见（DB 化）+ 收件箱运行时面板（对话过程像 DSH 一样可见）
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户批注「看不到对话过程/要展示 skills·MCP·提示词·上下文——Always-on 不等于隐藏」：①`/run-events` 从内存环（重启清零=现症根因）改读 gah.db events（data JSON 还原+最新 500 条），压缩/回信事件补抓入库，死代码环删除；②web 时间线 `assistant-message`（loop 本就逐轮发全量消息）映射「模型输出」按文本渲染+后续工具调用行提示；③新增 `GET /runtime`+收件箱「运行时」可折叠面板（上下文窗口/最近一轮用量/会话消息数/压缩次数、内置+MCP 工具名单、技能清单、AGENTS.md 全文 32KB 同口径）；vitest 106 绿；scratch 浏览器 E2E 全过（9 行对话过程+面板四块）
- **相关坑**：无 ｜ 需求：[requirements/20261203-runtime-visibility.md](../requirements/20261203-runtime-visibility.md) ｜ 细档：无

### T-113 设置页「全盘秒搜」独立成页（用户裁决：塞在快捷键页是 T-097 收口错位）
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户报「全盘秒搜菜单放错地方」——T-097 当年以「入口仅 Ctrl+Q、托盘项已撤」把引擎设置组（索引状态/重建索引/快照目录）收进快捷键页，键位提示混在同页；移出为独立导航页（插在活动监控后，导航 7→8 项），键位录入仍留快捷键页（通用页「键位见快捷键页」引用文案不受影响）；build-check ctest 绿+生产重链重启（17360+侧车 18660）
- **相关坑**：无 ｜ 细档：无

### T-112 代办面板底部灰线根修（T-095 单行时代分隔线未随两行改版归位）
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户报面板底部灰线——截图像素取证=height()-46 处 1px「输入行分隔线」透过简介编辑器半透明背景显形（T-100 两行改版后旧 kInputH 口径正落编辑器中间）；归位到 height()-kInputBlockH（与列表视口底缘 listBottom 同源）；build-check ctest 绿+生产树重链重启（exe 16:56>源码 16:55，P-103 口径），实例 34536+侧车 30128
- **相关坑**：P-110 ｜ 细档：无

### T-111 改名前存量脏值取证与清理（ini pin/saveDir 残留旧安装目录）
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户报设置页残留旧安装目录路径（D:/PopTools 同源口径）——取证：D 盘目录已清（11-30 卸载全清）+源码全库零命中，脏值系 11-30 保全 API Key **原样复制**的 ini 携带的旧默认值（12-03 只修过 apiKey 没人动它）；隐患=贴图落盘 mkpath 会复活该目录（PinWindow.cpp:131）；体面退出→删 [pin] saveDir（回落默认 exe 旁 tempGoodyBox）+死键 [dsh] ballPos→重启实证（ini 零命中、GoodyBox 26232+侧车 31680）
- **相关坑**：无 ｜ 细档：无 ｜ **遗留待裁决**：改名前安装版升级链用户的 ini 有同款脏值（贴一次图即复活旧目录），代码级一次性迁移需把旧品牌串写回源码（与 T-101 零旧名纪律冲突）——待用户定

### T-110 收件箱分页条件查询（管理系统风格，v0.6.2 批次）
- **执行智能体**：Agent_20261203163000
- **结果**：✅ GET /inbox 四维过滤（状态/来源（前缀档 task:* 归类）/时间窗/文本包含大小写不敏感）+page/pageSize 切片（待执行·执行中置顶，终态最新在前，返回 total/page/pageSize）；web 筛选条+分页条（每页 20/50/100、条件变更即查、文本 300ms 防抖、重置、删后越界自动回退末页、刷新保持当前页、展开条目刷新后自动恢复）；vitest 105 绿；scratch 实例浏览器 E2E 全项 PASS（筛选/叠加/重置/文本/派活置顶/多选批量删）；生产侧车杀旧补拉生效（21184→26548）
- **相关坑**：无 ｜ 细档：无（git 提交即全量交接）

### T-109 收件箱增删查+自动化任务页+本地数据库（三批一日落地，v0.6.2 批次）
- **执行智能体**：Agent_20261202122000
- **结果**：✅ 三批全落地（批1 0cde46a 后续…见 git log：批1 收件箱增删查+删动态页 / 批2 06372e4 node:sqlite 落库 / 批3 3f45129 CRON+间隔可调+第四视图 / 修复 feaa4f7 幂等+745b5a2 P-108 时刻注入 / 0cde46a 架构核对当场修）；vitest 104 绿+domain_tests 绿；E2E：用户 CRON 任务（* * * * *）真机到点触发回复「CRON 触发」；需求单 requirements/20261203-inbox-cron-db.md
- **相关坑**：P-107 ｜ 细档：无（需求单+git 提交即全量交接）

### T-108 GAH 自研智能体全里程碑（M0~M3 一日四段落地，DSH 退役）
- **执行智能体**：Agent_20261202122000
- **结果**：✅ 蓝图 §6 四里程碑全部落地（M0 a6e7575+3b7b260 / M1 ef76d45·3d69c84·4c35261·8c84b5f / M2 84f0bc5·93e06f2·6cc7807·0307701 / M3 2fe432e·7fc4005）；vitest 61 绿 + domain_tests 114 绿；真机验证：M0 演示、M1 真调域工具、M2 收件表→自排延迟唤醒→outbox 全链、M3 三件套 3/3 done+DSH 清场零残留；**DSH 全链退役**（DshModule/DshProvision/ui_dsh 摘除，tools/dsh 数据备查不碰）；perf 基线 361ms/969MB（秒搜索引常驻）；进入真机一周观察期（见当前任务块）
- **相关坑**：P-104 ｜ 细档：无（本块+蓝图+git 提交即全量交接，蓝图 docs/design/20261202-agent-harness-blueprint.md）

### T-107 always-on 个人智能体蓝图：路线 A 自研 GAH 裁决 + 三视图交互模型 + 上下文模型定稿
- **执行智能体**：Agent_20261202122000
- **结果**：✅ 蓝图 v1 获用户批准动工（[design/20261202-agent-harness-blueprint.md](design/20261202-agent-harness-blueprint.md)：§2 三视图、§2.5 上下文五层装配+usage 压缩判据、架构图 assets/gah-architecture.svg）；整装 DSH 计划冻结 superseded，D1~D6 决议全存活；M0 已由 T-108 落地
- **相关坑**：— ｜ 细档：无（蓝图即交付物，本条自足）

> 按任务组织（不是按对话），最新的在最上面。编号从 T-001 递增，永不复用。
> 注：本节由 git 提交历史（2026-08-06 ~ 2026-08-24，共 19 个提交）在交接文档首次创建时整理而成。
> 维护智能体：Agent_20261117004800

> 更早：T-104~T-106 → [handover/archive/tasks-104-106.md](handover/archive/tasks-104-106.md)

> 更早：T-100（含追加）→ [handover/archive/tasks-100.md](handover/archive/tasks-100.md)
> 更早：T-102~T-103 → [handover/archive/tasks-102-103.md](handover/archive/tasks-102-103.md)
> 更早：T-101 → [handover/archive/tasks-101.md](handover/archive/tasks-101.md)
> ｜ T-099 → [handover/archive/tasks-099.md](handover/archive/tasks-099.md)
> 更早：T-097~T-098 → [handover/archive/tasks-097-098.md](handover/archive/tasks-097-098.md)
> ｜ T-095~T-096 → [handover/archive/tasks-095-096.md](handover/archive/tasks-095-096.md)
> ｜ T-093~T-094 → [handover/archive/tasks-093-094.md](handover/archive/tasks-093-094.md)
> ｜ T-087~T-091 → [handover/archive/tasks-087-091.md](handover/archive/tasks-087-091.md)
> ｜ T-083~T-086 → [handover/archive/tasks-083-086.md](handover/archive/tasks-083-086.md)
> ｜ T-078~T-082 → [handover/archive/tasks-078-082.md](handover/archive/tasks-078-082.md)
> ｜ T-077~T-077c → [handover/archive/tasks-077.md](handover/archive/tasks-077.md)
> ｜ T-075~T-076 → [handover/archive/tasks-075-076.md](handover/archive/tasks-075-076.md)
> ｜ T-066~T-073 → [handover/archive/tasks-066-073.md](handover/archive/tasks-066-073.md)
> ｜ T-059~T-065 → [handover/archive/tasks-059-065.md](handover/archive/tasks-059-065.md)
> ｜ T-001~T-020 → [handover/archive/tasks-001-020.md](handover/archive/tasks-001-020.md) ｜ T-021~T-036 → [handover/archive/tasks-021-036.md](handover/archive/tasks-021-036.md) ｜ T-037~T-040 → [handover/archive/tasks-037-040.md](handover/archive/tasks-037-040.md) ｜ T-041~T-046 → [handover/archive/tasks-041-046.md](handover/archive/tasks-041-046.md) ｜ T-047~T-058 → [handover/archive/tasks-047-058.md](handover/archive/tasks-047-058.md)

## 当前任务

**T-122 AI 待办标记与提案裁决（✅ 已落地+生产重链重启 2026-12-04；待用户验收）**
- 机制：AI 待办（todo_add 写入）自动带 ai 标记，日历/面板/搜索/提醒全滤（你看不见、不弹提醒，agent 自管）；AI 的增删改一律生成提案 → 桌面弹窗逐条裁决（每条附原因，三选：认可/继续保留/其他提示回注）→ 认可才生效
- prompt 已按批注重写：去掉「宁少勿滥」倾向；改后必须 todo_list 复核引用 id（防幻觉）；对照活动数据判断用户已完成→提完成提案（你的待办不删，只提案）
- 待用户验收：①下个整点（或对话里说「帮我记一条明天 10 点开会的待办」）触发提案弹窗——逐条试认可/保留/其他提示三选；②确认日历格子上不出现 AI 待办；③确认弹窗关后 10 分钟内不重复打扰
- 遗留候选：托盘气泡主动提醒有待办提案；AI 待办专用查看面板

**T-120 网页侧边栏+MCP 九模块拆分（✅ 已落地+批二反馈三连已修+生产重链重启 2026-12-04；待用户验收）**
- **批二（用户三连反馈，已修）**：①原生设置双高亮根修（QSS 选中行底+静态左条退役，弹性条唯一指示）②网页栏目切换「消失再出现」根修（取证排除条本身；真凶=旧页瞬隐空窗，改交叉淡出叠层驻留）③网页风格对齐软件设置（Fluent dark token 整组：#202020 底/#2A2A2A 卡片/蓝 accent/Segoe UI Variable）④减少动态探测收编 fluent:: 单一出处
- 待用户逐项：①Ctrl+G 重开网页看新配色与弹性侧划线手感（快速连点几个栏目看双弹簧回弹+栏目交叉淡出过渡）；②MCP 页过一遍 9 个模块卡片（连接状态/整组开关/工具清单展开逐工具开关）；③「+ 添加」接一个自定义 stdio MCP server 试增删改查与「打开文件夹」；④智能体设置页改 BaseURL/Key/思考强度/上下文保存看热生效，「测试连接」试真实端点；⑤原生设置→智能体页：点「打开网页设置」直达网页智能体设置页；⑥打开设置对话框左右切换导航：确认只剩弹性条一个高亮、目测 Qt 弹性侧划线
- 关键口径：模型 API 只能在网页改（INI 旧键只读遗档，首启已自动迁入 config.json）；MCP 工具名 5 处改名有别名兼容（旧名可调）；用户自定义 MCP 首期仅 stdio
- 遗留候选：MCP「重连」按钮（McpHub.reconcile 已具备能力）、http/sse 自定义 server、tools/call 进程内二次隔离

**T-110~T-115 GAH web 大批次（✅ 全部落地+生产生效 2026-12-03；待用户过目）**
- 已落地：收件箱筛选分页（T-110）/ 时间线 DB 化+对话过程可见（T-114）/ 七栏目重构（T-115：对话 DSH 风格、收件箱提问卡、上下文管理、技能/MCP 逐项开关、个性化提示词编辑、删任务页）
- 待用户逐项：①刷新浏览器（Ctrl+G 链接）逐栏目过一遍；②对话页空态欢迎词与开聊后布局切换观感；③上下文管理删一条消息+注入一条试效果；④技能/MCP 开关试一个；⑤提示词页改一句保存看下轮生效
- 遗留候选（不急）：MCP 重连按钮、对话历史加载（chat.jsonl 回放）、欢迎词文案自定义、AI 独立 task 工具
- 口径备忘：任务定义仍在 user-tasks.json；gah 改动只需重启侧车（Node 直跑 TS），无 C++ 改动不重链 exe

**T-109 收件箱增删查+自动化任务页+本地数据库（✅ 三批全完成 2026-12-03；需求单 requirements/20261203-inbox-cron-db.md）**
- 批1：收件箱增删查——增（派活输入框）/删（多选勾选+批量 tombstone，单删按钮）/查（列表+**每条目展开专属工作流时间线**，run-events 环 50 run×500 条）；动态页整页删除（用户裁决）
- 批2：node:sqlite `gah.db`（runs 全量持久化含 chat+wake 冷回填 / events 逐事件）；GET /query 结构化过滤+POST /query/select（SELECT-only 单语句+runs/events 白名单+500 行上限）
- 批3：自动化任务第四视图——**内置三件套间隔可调**（builtin-overrides.json 跨进程文件协议：GAH 自动化任务页写→AgentInboxModule 30s 缓存读，dueScheduledTasks 参数化 elapsed-hours）+**用户自定义 CRON**（五段零依赖解析器，枚举/区间/步进，dom+dow 取或；user-tasks.json 上限 20；GAH 侧 30s 节拍派发分钟桶去重）；**E2E 真机 PASS**（每分钟任务到点触发，agent 回复「CRON 触发」）
- **待用户逐项**：①web 过一遍收件箱（增/多选删/条目展开工作流）与自动化任务页（改内置间隔/建自定义 CRON）；②观察期事项不变（A1/A2 窗口、A6 死信演练、划词翻译走 GAH 评估）
- 已知边界：内置 prompt 内容锁定（间隔可调内容不可改）；自定义任务 GAH 侧调度（GoodyBox 停机期间到点不补跑，重启后从下个匹配分钟起）

**GAH 可观测性批次 + v0.6.1 正式发版（已完成，Release 已上线）**
- 目标：web 一站式看收件表/三件套频率内容报错/工具调用明细；「大模型 API」设置归位智能体页（用户质疑「key 凭什么在翻译页」）
- 已完成：①gah/src/obs/obs.ts 新模块——feed 事件 JSONL 落盘（obs/ 目录，2MB 单代轮转）+ 工具统计（`错误：` 前缀口径）+ 三件套调度统计（scheduleKind 措辞判别）+ 重启回放重建；②gateway `GET /inbox`（wake 队列镜像，文本 4000 截断）/`GET /obs`（快照）+ `/events?replay=0`；③web 四视图：新增收件箱 tab（来源/状态/全文 `<details>` 展开）、动态页双统计表（15s 轻刷新）+ 事件行点击展开全文；④三件套 run 失败写 outbox `失败-<kind>-<runId8>.md` → 桌面 AgentOutboxModule 托盘气泡（成功静默，main.ts catch 块）；⑤C++：apiGroup 整组自 buildTranslatePage 移驻 buildGoodyPage 顶部（存储键不动零迁移），keyCard/gahKeepCard 文案改主家口径，「三视图」→「四视图」两处
- 验证：vitest 82 绿（+9：obs 6 + gateway 3）+ tsc 干净；C++ Release 构建 + domain_tests 绿；test key（用户提供 DeepSeek）起临时 GAH_HOME 冒烟实例——真实 run 调 goodybox_system_info → /obs tools 计数 1、calls 带全参数结果、events.jsonl 7 行落盘、/events?replay=0 零回放
- 待办：①web 实机浏览器过一遍四视图（用户侧）；②失败气泡真机触发待演练（同 A6）；③0.5.1 装机用户更新提示路径待真机确认（UpdateChecker 指向 /releases/latest，v0.6.1 已就位）
- **GAH 随包分发补口（5fd7bed 已推，用户令「那不得修复吗」）**：此前安装包不带 gah/，装机后智能体起不来（发布级缺口）。GahModule::gahNodeExe 三级解析（GOODYBOX_GAH_NODE > appDir/gah-node/node.exe > PATH）+ temp_scripts/script_20261203_010916_pack_gah_runtime.py 铺装（gah 源+生产依赖 24MB + Node24 89MB）；真机实证侧车走随包 node；包 71→94MB，ISCC 日志核验 gah/web/node_modules/gah-node 全入包。**教训：`| tail` 会吞构建失败退出码（P-106），构建锁 exe 需先 --quit（P-075 同型）**
- **v0.6.1 发版（321a29d 已推，Release 已上线）**：v0.6.0 标签在 9b048bd 旧提交（11-29，GAH 之前）——不改写公开历史，升版 0.6.1（CMakeLists+iss）。发布经 temp_scripts/script_20261203_011800_gh_release.py（gh CLI 未装，走 API；token 经 git credential fill 仅内存用）：Release id 466649250，资产 97,976,742B，API 核验 tag=v0.6.1/draft=false/asset uploaded
- 运行位：GoodyBox 0.6.1 重启实例 + 侧车 PID 19900（gah-node/node.exe 跑 repo gah——随包 node 真机生效）；安装包 `dist/GoodyBox-Setup-0.6.1-20261203_0117.exe`（0.6.0 旧包已按纪律删）

**真机一周观察期（T-108 M3 收官后进入，2026-12-02 起；GAH 全里程碑 M0~M3 已落地，DSH 已退役）**
- **观察期事件三终验（12-03 17:01）**：修复后首个整点批次全链真数据通过——activity_daily 传 2026-12-03（零幻觉）、agent 从活动推断新增 3 条代办+标记完成「给龙老师庆祝生日」、日报 2686B 落盘（daily/2026-12-03.md）→日历有记录；P-107/P-108/P-109 三连修复闭环
- **观察期事件三（12-03 16:0x）**：用户报「监控开了但日历星期四无【有记录】」——取证链：监控正常在录（今日 textlog 133K）→ P-108 时钟已注入但模型仍传 2026-02-14（P-109 历史污染主导）→ 修复=三件套 prompt 字面日期注入+中毒时间线归档重开；17:01 整点后台验证中
- **观察期事件二（12-03 10:2x，11:00 生产确认）**：定时归纳 wake 报 tool 消息协议 400——压缩基线带毒（P-107），三层修复+副本治愈验证；**11:00 整点批次生产实锤 2/2 done 零错误**（wake.jsonl 折叠核验），每小时任务恢复；GAH 21000 带修复运行
- **观察期事件（22:26）**：Explorer 外壳崩溃重启（WER 实锤）+ GoodyBox 静默退出（P-105，根因未定，退出路径已加行车记录仪）——已重启恢复服务（GoodyBox PID 24056/GAH 31952），再发生按留痕定位
- **A1~A6 验收对照**：A1 会话垃圾归零 ✅（结构性满足——GAH 单时间线+分集，无会话爆炸面，待一周窗口确认）；A2 跨轮接续 ✅（MEMORY.md/主题文件/压缩 checkpoint，待一周窗口确认）；A3 follow-up ✅（schedule_wake durable 延迟投递，真机全链实证）；A4 围栏 ✅（fs 工具层围栏+审批白名单，测试锁定；OS ACL 后置）；A5 手动卡 ✅ 链路实证（收件表→排空→响应<60s；卡 UI 待用户 Ctrl+Alt+G 实按）；A6 ⚠️ 退避/死信判定=domain_tests 锁定，真机死信场景未演练
- **性能红线自查（perf_baseline 17:0x 两轮）**：启动 361~441ms（历史 54~66ms——增量来自 T-093 秒搜与 M2 新模块，功能性增长无红线条款）；主进程 969MB（T-093 五卷秒搜内存索引 ~650MB 功能性常驻+基线 35MB，非泄漏）；OCR 子进程 0（懒启动未用）；拍回调全部毫秒级（排空/调度/看门狗均为进程快照+小文档，网络全异步 QNAM）
- **用户知情权批次 ✅（2026-12-02 18:0x，用户问「记忆为空+在哪看工作状态」驱动）**：①memory 种子仅缺才建（自我定位+看板指引，真机落盘实证——治「记忆为空」第一印象，已有记忆永不触碰）；②gateway `GET /status` 状态看板（队列/排定/下次唤醒/任务分态/挂起提问/记忆行数/model，鉴权口径同源）+三视图动态页状态条 5s 轮询；③manual/answer 源 run 完成自动写 outbox 回复→托盘气泡（手动卡闭环：派活回执→干完回复合达，不用守网页）；④设置页状态行扩展「队列 N · 排定 M · 待确认 K」（读 GAH 家小文件 30s 缓存）。vitest 65 绿
- **待用户逐项**：①一周内日常使用观察 A1/A2（会话垃圾=0、跨轮「昨天说的」接得住）；②Ctrl+Alt+G 手动卡实按派活；③Ctrl+G / 设置页智能体「打开」进三视图聊天；④对管家说「两小时后提醒我××」验证 follow-up；⑤（可选）开启活动监控后看日报落盘；⑥若需 GLM/OpenAI 预设：提供有效 key 写 GAH_HOME/config.json（DeepSeek 已实测通）
- **架构核对（2026-12-02 18:2x，蓝图逐条比对）——A 级五项已全修复（2026-12-02 18:4x，0cde46a+f0ff89e，用户令「修复」）**：①chat 分集/归档——idle 30min（config.chatIdleMinutes 可配）超时分集，归档不经压缩移 chat/archive/，boot/30s 节拍/每次对话前三重巡检（session/episodes.ts 纯函数）；②单轮超窗 spill 兜底——400+溢出文案判定→>16K 字符工具结果落盘 spill/ 原位替换指引→同轮回退重试（loop spillDir 选项+spill 事件，compaction/spill.ts）；⑤AGENTS.md 管家版预置仅缺才建（prompt/agents-seed.ts：D5 六域/D4 双禁令/D1 记忆纪律/outbox+schedule_wake 约定，真机落盘实证，用户改写为准）；③mcp_server 孤儿当场修（taskkill /T 杀树）；vitest 73 绿。**遗留仅 ④session 端点组**（会话考据 API，三视图够日常，按需再落）。B 级已声明偏差：对话插队 steer（v1 互斥排队）、ripgrep/jobs 后置、quirks 逐商未开、GahProvision 未单列（模板纪律未破）、wake.jsonl 无截断。C 级当场修两处（孤儿杀树+手动卡失焦即收 0cde46a）
- **DSH 直接退役清尾（用户裁决「直接退」，免观察定案）**：`scripts/install_dsh.py`/`pack_dsh_runtime.py` 已删（git 历史可考）、`Paths::dshHome` 出口摘除、磁盘 `tools/dsh`+`tools/node` 摘除、托管家 dsh 数据目录打包墓碑 `%LOCALAPPDATA%/GoodyBox/dsh-retired-20261202.zip` 后删除（1.8MB，含 sessions/storages，可随时手删或解包考据）；其余已知边界：审批 seam 只挡未知工具名（内容级越界靠围栏+提示词禁令，OS ACL 后置）、发件日计数进程内存不持久、grep 为纯 TS 实现（ripgrep 后置可选）
- **红线提醒**：`--quit` 是体面退出（托盘同链），taskkill 强杀 GoodyBox.exe 仍是 P-080 红线；perf_baseline 已改走 --quit

> 12-02 时代真机验证块（T-104 网页版 DSH 终验 / T-105+T-106 /optimize / T-100 批 / T-095 代办卡片化 / 旧机 T-088~T-091 / C 机 Phase 1）→ [handover/archive/current-superseded-1202.md](handover/archive/current-superseded-1202.md)
**在途一：T-074 DeepSeek Harness 全量照搬（M0-M3 全部落码，待用户真机验收）**
- 验收手册 docs/20261122-t074-m3-acceptance.md 七项，待用户按步验收后结算（窗口形态以 T-078 后为准：唤起官方桌面端）；进度块全文 → [handover/archive/current-t074-progress-20261121-22.md](handover/archive/current-t074-progress-20261121-22.md) ｜ 相关坑：P-072/P-073/P-074/P-075

**在途二：~~T-078 M2 安装器编排~~ 已由 T-083 应用内安装向导替代（2026-11-30 结算，不再做）**
- iss 注释「本安装器不联网，桌面端改由 GoodyBox 应用内安装向导按需下载静默装」落字；悬浮球新形态用户另议；细档 [handover/t078_dsh_desktop_migration.md](handover/t078_dsh_desktop_migration.md)

**待开工：Phase 3 dsh bundle 化（动工条件未齐：P1/P2 代码已落地 ✅ + core 真机稳定一周（未满）+ 用户批准（未批））**
- P3-1 PoC 先行（activity_daily 单工具）；计划：[docs/design/20261130-architecture-refactor-plan.md](../design/20261130-architecture-refactor-plan.md) §Phase 3。Phase 2 已随 T-085 落地（dd4f816），用户侧下次 GoodyBox 启动会看到：日报任务 prompt 自动原位升级 v2 + AGENTS.md 托管基线刷新（均无需操作）

**T-082 遗留（/optimize）**：界面改动与两条异步路径（保存截图、截图历史 OCR）待用户真机验证；待用户决策 10 项与后置批（覆盖率工具、domain_tests 拆分、F1 主链线程池化等）见 [docs/optimization/ledger.md](../optimization/ledger.md)

**候修**：T-081 钩子 DLL 孤儿态根修（宿主死亡自检+撤子类化+孤儿自卸载，见 P-080）；T-079 运行中换屏回归待用户下次换屏验证。

> 已提交待验收（验收清单原文 → [handover/archive/current-pending-acceptance-1118-1121.md](handover/archive/current-pending-acceptance-1118-1121.md)）：T-072 日程编辑器双修
>（f4f0f4f）｜ T-071 UI 收编+效率批（5887ee9..78abd32）｜ T-070 Goody 按 dsh 形式重构（4e153c6）｜ T-069b 托盘精简+F1 打桩（8ebd1cd）｜ T-069 Win11 Fluent 改版（2cbd47d）｜
> T-067 Goody 起居注+日历摘要（d3c926d）——注：其中 T-070 的 GoodyWindow 前端与 T-067 的
> 定时成文链路已被 T-074 dsh 原样移植改道（对话/日报走 dsh），验收项相应作废。

> 更早当前任务验收块（T-059/T-060/T-064/T-062+收纳盒，已被 v0.5.0/v0.5.1 发版覆盖）→
> [handover/archive/current-superseded-1117-1118.md](handover/archive/current-superseded-1117-1118.md)

**已定待开工：T-050 阶段三（管家总览 + 全历史检索）**——需求单 requirements/20261111-goody-ui.md 附录 A（体量 M）：
- HistorySearchTool：monitor 五流 + goody/daily + 聊天史 + memory 索引统一检索；域侧已就绪

**遗留候修（非阻塞，P3 级）**：R5-B3（PinWindow 数量上限）/ R5-B4（F3 剪贴板无图静默）；R6-C17/C18 缓议；SnapshotOcrPipeline 归属防护残余理论窗口；ClipboardListener 哈希口径；ChatSession 序列口径；流式光标"▍"；日历 DPR 变更/多屏未自适应（主屏物理一次构建，见细档 t054 §2——拓扑重建+矩形换算已由 T-079 根修，余 renderer 不随屏几何重建）

**移交备忘**：①API Key：**本机（C 机）ini = build/Release/GoodyBox.ini**（11-30 自安装版**原样复制**的保全件 + 12-03 补写 test key；红线不变：不入仓库、不许读取外传）。**T-111（12-03 16:5x）已清理其携带的改名前存量脏值**：删 [pin] saveDir 旧安装目录值（贴图回落默认 exe 旁 tempGoodyBox）+死键 [dsh] ballPos——教训：原样复制 ini 会把旧默认值一起搬走，洗名/换装后要过一遍存量键；②重建前杀 GoodyBox.exe（旧名 GoodyBox.exe 同杀）+ RapidOCR-json.exe；③崩溃自诊日志在 build/Release/crash/（产物名 GoodyBox-*.dmp/.log）；④本机屏幕 150% DPI（物理=逻辑×1.5）；⑤跑 ctest 前 GetAsyncKeyState 自检无 Ctrl/Alt 残留（历史夜间实验曾泄漏修饰键卡下，见 P-046）；⑥桌面日历与 rlqd 复刻版/原版 DesktopCal 不可同时运行（都子类化同两个桌面窗口）；⑦**改名后的数据身份 pin 清单（T-086，勿"顺手统一"）**：QStandardPaths org/app=GoodyBox（数据根 %LOCALAPPDATA%\GoodyBox\GoodyBox）、GoodyBox.ini、tempGoodyBox、MCP 工具前缀 goodybox_*、serverInfo "goodybox"、窗口类名/mutex/共享段/hook DLL（GoodyBoxCalendarHook*）、CMake 中间库目标 goodybox_*、命名空间 goodybox、自启注册表键名 "GoodyBox"、dsh-setup 旧 zip 名——全部是数据/协议/运行时身份，改名换值=数据搬家或断链。安装版已于 2026-11-30 应用户要求卸载（unins000 静默卸 + 悬空自启键删除 + ini/tempGoodyBox 残留清理，D:\GoodyBox 全清）；现仅存开发实例 build/Release/GoodyBox.exe，自启如需在设置页重开（写同名 Run 键 GoodyBox）。**DSH 托管家（T-104）= `%LOCALAPPDATA%\GoodyBox\dsh` 单层**（Paths::dshHome，sidecar 以 DSH_HOME 注入，patch 在其 profiles/web/cordis.patch.yml；程序在 tools/node|dsh）；旧 `~/.dsh` 已随 T-104 授权删除；%LOCALAPPDATA%\GoodyBox\GoodyBox\dsh 是成文/种子数据（digestDir）——**别把托管家与 digestDir 混为一谈，也别按 P-073 时代的 dsh-home 口径去别处找 patch**

### 功能候选（未排期——下一会话可直接从表内挑活）

> 选型标准（T-037 头脑风暴与用户确认过）：**热键一按即用、全局生效、复用现有服务、单模块自包含**；
> 新模块按「新增功能模块 checklist」（项目快照后、T-036 后为 5 处编辑）接入。体量：S=半天内 / M=1~2 个会话段 / L=需立项。
> 已否决：批量图片 OCR（用户 2026-11-01 明确砍掉，勿再提）。

| # | 功能 | 说明与实现要点 | 复用 | 体量 |
|---|---|---|---|---|
| 2026-12-01 23:15 | Agent_20261201201000 | 历史(T-103 再追加) / 台账 / ui(DesktopWallpaperProvider 磨砂 1/6+r10×2+降饱和20%+毛玻璃卡说明透视语义) / 本机(23:11 重链拉起) / git(本笔提交推送) | T-103 再追加：磨砂力度取中（轮廓可辨认）+「毛玻璃关=清晰透视桌面」双模式语义（几何排查对位无错，分歧在磨砂预期） | ctest 全绿 |
| 1 | **窗口管理三件套**（置顶/半透明/移屏置中） | 热键作用于鼠标下窗口：`SetWindowPos` 置顶切换、`SetLayeredWindowAttributes` 透明度、跨屏居中（ScreenCapturer 多屏几何现成）。不依赖任何现有服务，是验证新模块接入 checklist 的最佳试验田 | GlobalHotKey + Win32 | S×3 |
| 2 | **全局取色** | 不进截图模式，热键直接吸色（放大镜 + Hex 进剪贴板并气泡提示）。screenColorAt + 取色卡片绘制已存在，独立小热键即可 | 取色管线 | S |
| 3 | **延时截图** | 托盘菜单「3 秒后截图」，截弹窗/悬停态；QTimer + startCapture 即可 | 截图管线 | S |
| 4 | **QR 生成** | 划词卡片/贴图右键「生成二维码」（悬浮展示 + 保存）。zxing-cpp 编码器已在包内，当前 CMake `BUILD_WRITERS=OFF`，打开并加 `ZXing::WriteBarcode` 调用即可 | zxing-cpp | S/M |
| 5 | **OCR 多语言切换** | 随包仅中/英模型（T-041 已裁 4 套多语言 rec，恢复见 install_rapidocr.py 的 TRIM_REC_MODELS），服务启动参数固定简中；切换需按语言重启子进程换 rec 模型（或每语言一实例），设置/工具栏加语言选择。注意与「简中默认行为对齐」决策的关系 | RapidOcrService | S/M |
| 6 | **剪贴板监听翻译** | QClipboard::dataChanged 检测外文自动弹卡（可开关、防打扰节流）。遵守性能红线第 2 条：监听按需启用 | TranslateCard 全套 | M |
| 7 | **截图历史面板** | 最近 N 张截图托盘面板，回看/重贴/复制；PinWindow 落盘 tempGoodyBox 已是天然素材 | PinWindow 落盘 | M |
| 8 | **剪贴板历史** | 文字+图片统一历史、搜索后粘贴（Win+V 增强）；独立新面板 + 全局热键，体量最大 | GlobalHotKey + 新 UI | M/L |

> 决策待用户：①UI 现代化第二批范围提案（已批准做，见 T-041）；其余已结算（ch v4 rec 已切、语言裁剪、0.4.0 发版见 T-041/T-047）。

> 备注 1：安装包瘦身以归档条目 T-027 为起点；其记录的两个后续可选项中「换 RapidOCR-json 引擎」已由 T-040 落地，剩余可选项为 opencv 最小化重建。
> 备注 2：T-034~T-050（阶段一二）已全部提交（最新 5a00f7e），工作区干净；夜间批次工程细节见 [handover/t047_048_050_night_batch.md](handover/t047_048_050_night_batch.md)。

## 踩坑记录

> 每条坑必须链接到产生它的历史任务条目。
> 维护智能体：Agent_20261117004800

### P-112 agent 空口宣称完成误导台账——「新增 3 条待办」从未落盘
- **关联任务**：T-108 观察期事件三 / T-121 诊断 ｜ 记录智能体：Agent_20261203163000
- **现象**：12-03 17:01 待办任务回复「代办已更新：新增 3 条并标记完成」被台账采信为真实写入；T-121 取证：全库 `todo_add/complete` 调用数=0，tasks.json 无任何 agent 特征条目——agent 只改了自己的记忆文件就口头宣称完成。
- **原因**：工具面存在但 agent 未调用即宣称完成（幻觉式收尾）；台账以 reply 文本为证据，未核工具调用事件/数据落盘。
- **解决**：诊断澄清（P-099 教训的变体——不仅指令要可执行，**完成宣称也必须以 tool-call 事件或数据落盘为准**）；候选根治=待办 prompt 强制「写后必须 todo_list 复核并引用条目 id」（待用户裁决）。

### P-111 编译期宏注入静态库不可达——模块 id 字符串化落到标识符本身
- **关联任务**：T-120 ｜ 记录智能体：Agent_20261203163000
- **现象**：goodybox_mcp_digest.exe 启动报 `unknown module 'GOODYBOX_MCP_MODULE'`——宏被字符串化成标识符名而非模块 id。
- **原因**：GOODYBOX_MCP_MODULE 只注入 exe 目标的 module_main.cpp 编译单元，公共泵在 goodybox_mcpserver 静态库里编译时没有该宏；MSVC `/D X="v"` 命令行引号还会被吃。
- **解决**：模块 id 改运行时参数（薄入口两级宏字符串化后传 `runMcpServerModule(id, argc, argv)`）；教训：**编译期宏只在注入的那个编译单元可见，跨编译单元的数据走运行时参数，别让库猜目标**。

### P-110 bat 文件含 UTF-8 中文注释——GBK 控制台误解析整批炸掉
- **关联任务**：T-112 ｜ 记录智能体：Agent_20261203163000
- **现象**：bat 首部中文 rem 注释（UTF-8 无 BOM）被 GBK 控制台拆成乱码伪命令，报「不是内部或外部命令」，vcvars 调用根本没执行到。
- **原因**：cmd 按 OEM 代码页（GBK）逐行解析，UTF-8 多字节序列跨界被截断成伪命令。
- **解决**：bat 一律纯 ASCII（注释英文化）；教训：bat 是写给 cmd 读的，编码必须跟随控制台代码页——中文注释放 bat 里就是埋雷。

### P-109 日期幻觉历史污染——时钟注入被满屏旧日期历史主导，模型继续模仿错日期
- **关联任务**：T-108 观察期 ｜ 记录智能体：Agent_20261202122000
- **现象**：P-108 时钟注入上线后 2 小时，activity_daily 仍传「2026-02-14」——用户监控已开、数据在录，但日报仍空、日历无【有记录】。
- **原因**：wake 时间线满屏 2026-02-14 的工具调用/结果/outbox 文件名（P-108 修复前的中毒输出），deepseek-chat 按历史主导模式模仿，系统提示的权威时钟被无视。
- **解决**：双刀——①scheduleTick 三件套 prompt 首行注入字面日期「今天是 YYYY-MM-DD（当地时间，下同），不是任何其他日期」（零推理）；②中毒时间线归档 session-archive/ 重开生（audit 保留）。教训：提示词注入权威事实 ≠ 模型会遵守，历史上下文的统计主导性更强；定时类 prompt 必须携带字面日期，绝不给模型推理空间。

### P-108 提示词缺当前时刻——agent 瞎猜日期，域工具查空数据
- **关联任务**：T-108 观察期 ｜ 记录智能体：Agent_20261202122000
- **现象**：定时归纳调 goodybox_activity_daily 传「2026-02-14」（非今天）→ 全天空数据→「本小时无新增活动」；此前 outbox 文件名「2026-02-14-喝水提醒」同病根。用户疑惑「监控开了为什么没内容」。
- **原因**：system prompt 无任何当前时间信息，模型自行幻觉日期；且提示词为 boot 期一次性装配，长驻进程即便注入也会陈旧。
- **解决**：currentTimeLine（日期+星期+HH:mm+「日期以此为准」）经 loop.run systemPromptOverride 每轮装配刷新（wake/chat 均改 per-run）；教训：agent 提示词永远要有权威时钟，「今天」绝不能靠模型记忆。

### P-107 压缩基线带毒——tool 消息协议 400，每小时任务全部第一轮失败
- **关联任务**：T-108 观察期 ｜ 记录智能体：Agent_20261202122000
- **现象**：定时归纳 wake 报 `LoopError: tool 消息必须响应前置 tool_calls`（DeepSeek 400），wake 时间线上所有任务第一轮即失败。
- **原因**：压缩保留尾部可从 tool 消息开头（发起方 assistant 被切进浓缩段）→ 基线含悬空 tool 消息，违反 provider 协议不变量。
- **解决**：三层——sanitizeToolPairing 净化器（悬空 tool 摘除/未应答 tool_calls 整组摘除留标记）装配时净化；压缩边界回退纳入发起 assistant+基线净化双保险；治愈验证用生产中毒会话真实副本真机跑通（修复前必 400）。教训：切分消息历史必须保住「tool↔tool_calls」配对不变量，协议约束要有机内守门员。

### P-106 构建失败被 `| tail` 吞掉——exe 未更新却以为编入
- **关联任务**：可观测性批次（GAH 随包分发）｜ 记录智能体：Agent_20261203004000
- **现象**：改 GahModule.cpp 后 cmake --build 报 exit=0，但 exe 时间戳仍是旧值、二进制无新串——实际是 LNK1104（GoodyBox 在跑锁 exe），错误被管道尾巴吞掉、`$?` 取到的是 tail 的 0。
- **解决**：构建输出重定向到文件再查退出码与错误行，或 `PIPESTATUS`；构建前先 `--quit` 体面退出（P-075 同型锁）。教训：管道链的 `$?` 只代表最后一段，关键命令的退出码必须显式取。

### P-105 GoodyBox 静默退出 + Explorer 外壳崩溃（根因未定，观测中）
- **关联任务**：T-108 观察期 ｜ 记录智能体：Agent_20261202122000
- **现象**：22:26 Explorer 崩溃重启（BEX64/ntdll c0000409，WER 实锤）；GoodyBox 进程消失但零痕迹（无转储/WER/事件记录/crash 目录）——有序退出或静默崩溃不可辨。用户未见任何弹窗。
- **原因**：未定。候选：①日历钩子 DLL 与外壳互为因果（P-080 家族：宿主先死→钩子孤儿→数分钟后 explorer 崩）；②外壳先崩→GoodyBox 表面宿主/托盘链失效退出。当晚 21:5x-22:1x 曾删 tools/dsh+tools/node（M3 直接退清尾），时序相邻但 M3 二进制无 tools 依赖，因果存疑。
- **解决**：退出路径可观测化（main 事件循环退出 rc 留痕+MainWindow 反装配开始留痕→qt 日志）——下次再发生即可辨「有序退出 vs 崩溃/强杀」；教训：宿主进程自身退出无痕迹是长驻应用的观测盲区，退出路径要有行车记录仪。

### P-104 GAH 源根解析层级误写三级——静默失败用户侧零可见
- **关联任务**：T-108 ｜ 记录智能体：Agent_20261202122000
- **现象**：真机拉起后 GAH 未起——GAH_HOME 无新 pidfile、进程表无 node main.ts，GoodyBox 本体一切正常。
- **原因**：gahSourceRoot() 从 build/Release 上溯误写三级（../../.. 解析到 F:/gah），解析落空只 qWarning 一次 + 看门狗静默空转，无任何用户可见面。
- **解决**：改两级（exe→仓库根段数现算）；教训——「静默告警+周期重试」等于对用户隐身，解析类失败要么首启显式上报（气泡），要么告警进可观测面；路径上溯层级数一数再写。
### P-103 台账误记「重链已编入」未验产物——例行拉起误判并抢锁反噬重链
- **关联任务**：T-104 追加 ｜ 记录智能体：Agent_20261202122000
- **现象**：11:39 台账宣称「4c47d13 含清隐已编入」，实际清隐代码 12:18 才首次被编译且 12:21 LNK1104 失败（t104b 终止无回写）；后续会话据此误判「exe 无需重建」，12:20 例行拉起旧 exe 恰好锁死文件。
- **原因**：验证只看 ctest 通过与提交号，未核 exe mtime 是否晚于最后代码提交；LNK1104 后 relay 终止且无人改账。
- **解决**：13:0x t104c 真重链（12:59:04）+ 二进制特征扫描复验。教训：**「已编入」以 exe mtime 晚于最后代码提交或特征扫描为准；拉起前先确认无接力重链在等（temp_scripts/relay_*），防抢锁。**

### P-101 Git Bash 环境二连：裸调 build-check exe 报 127；后台代理 cwd 重置误落文件
- **关联任务**：T-105 ｜ 记录智能体：Agent_20261202002700
- **现象**：①`build-check/Release/goodybox_domain_tests.exe` 在 Git Bash 裸调 exit 127（Qt6Core.dll 在同目录仍拒载），ctest -V 同 exe 正常；②子代理构建命令因 cwd 重置+引号转义故障把日志/Testing/ 误写项目根
- **原因**：①msys 加载器对 PATH/工作目录组合的 DLL 解析怪癖；②子代理长会话 shell cwd 不保（cd 不跨调用持久），相对路径重定向落错位置
- **解决**：统计一律走 `ctest --test-dir build-check -C Release -V`；子代理工单强制日志绝对路径；误落文件由主审清理。教训：**验证命令给绝对路径模板，禁止相对重定向**

### P-102 Edit 工具大文件多段编辑混入 LF 行尾
- **关联任务**：T-106 ｜ 记录智能体：Agent_20261202002700
- **现象**：R3-4 对 100% CRLF 的 SettingsDialog.cpp 多段 Edit 后，新增行成 LF 且既有孤立 CR 被归一化
- **原因**：Edit 写入按 LF 生成新行，与既有 CRLF 混合（P-095 同族新变体，工具侧而非手术脚本侧）
- **解决**：修改代理 Python 字节扫描（bareLF 计数）自检出并按快照还原字节形态，验收实证 100% CRLF。教训：**CRLF 文件大改后跑行尾扫描，混入即按快照还原**

### P-097 profile node_modules junction 悬空整片：worker 插件图静默失效成「服务不可用」
- **关联任务**：T-104 ｜ 记录智能体：Agent_20261202014500
- **现象**：DSH 全部「workspaceController is unavailable」、三件套投递停摆；宿主进程在跑、无崩溃无显式报错日志
- **原因**：~/.dsh/profiles/node_modules 242 个 junction 全指向已删除的 D:\dsh 内部运行时；cordis loader 带骨架上下文启动，插件图一片不载也不告警
- **解决**：内部 DSH 重装 tools/（相对路径）+ 托管家 junction 按旧布局逐名复刻。教训：**junction 目标树属运行时基座，删目录前先查谁在链接它；「服务不可用」先查插件图是否整片没载**
### P-098 会话 zstd 流内 cwd 戳不含目录改名：assertStoredIdentity 拒载级联罢工
- **关联任务**：T-104 ｜ 记录智能体：Agent_20261202014500
- **现象**：workspace 服务激活失败级联（workspaceController/sessionController pending），投递卡 pendingDelivery
- **原因**：T-101 改名只迁 slug 目录与注册表；session.v4.jsonl.zstd 多帧流内部身份头仍记旧品牌路径，且两品牌同为 8 字节，字符串核对肉眼全过
- **解决**：zstd 解压→字节替换 130 处→单帧重压缩归位（历史零损失）。教训：**数据迁移只改「文件名+注册表」不够，内容内嵌路径必须同批核对；洗名后字符串靠逐字节 dump 识破**

### P-099 prompt 写「删除本会话」但 agent 无删会话工具：指令不可执行，静默堆积
- **关联任务**：T-104 ｜ 记录智能体：Agent_20261202014500
- **现象**：三托管任务每次投递留一个会话，工作区列表堆到 20+；agent reasoning
  原文「I can't delete a session directly — there is no tool for that」
- **原因**：T-099 起设计依赖 agent 会话自删，但 harness 工具面无任何会话删除/
  归档工具（cordis 仅 inspect 无 invoke），指令从落地日起就不可执行
- **解决**：产品侧接管——看门狗每拍 gateway archiveSession 上一轮会话（T-104
  追加）；prompt 死指令候修（下次 prompt 版本化顺手删除）。教训：**给 agent 的
  指令先验工具面存在性，遵从度观察前先证可执行**

### P-092 声称「接力已挂」但实际未布防：用户退出后落空
- **关联任务**：T-098 ｜ 记录智能体：Agent_20261130222645
- **现象**：回复称重链接力已挂，用户退出后无重链无拉起（exe 仍是旧时间戳、无进程）
- **原因**：布防调用漏发——话术先行于动作，无机制约束「说了=做了」
- **解决**：当场补链（用户已退出则跳过等待直接重链拉起）。教训：**后台动作
  必须与布防调用同回合完成再回复；凡「已挂/已做」表述以工具回执为准**

### P-093 new_once 语义误读 + 版本链漏收真种子：托管任务钉死单会话、待办 prompt 永不升级
- **关联任务**：T-099 ｜ 记录智能体：Agent_20261201194000
- **现象**：三托管任务 UI 显示「当前关联会话」，每小时投递灌进同一会话；待办任务 prompt 停在
  T-089 原版（无 25 字/删会话口径），版本化升级从未生效
- **原因**：①T-098 把 new_once 当「每次新会话」用，实为「仅首次新建后复用」（首跑后桌面端把
  target 落定成 session）；②T-091 在源码原位改写种子，T-095 建版本链把改写版记为 v1，真种子
  漏收 → 本机活档逐字比对认不出，升级被「用户改造不动」规则挡住
- **解决**：target 列为托管字段升级 new_once/session→new；版本链补录真种子（取自 8de1fbc
  逐字）。教训：**外部系统枚举语义必须读其 schema 原文取证，不按字面猜；种子原位改写必断
  版本链——口径变更一律走「尾部追加新版」**

### P-089 fresh clone 无 temp_scripts/，后台任务重定向假成功（原记账 P-084，二次撞号终编 P-089）
- 关联任务：T-094 ｜ 记录智能体：Agent_20261201022600
- 现象：`uv run … > temp_scripts/x.log 2>&1; echo EXIT=$?` 秒退且报 0，无日志无产物。
- 原因：新克隆仓库无 temp_scripts/ 目录，重定向即失败；尾部 `; echo` 掩盖了真实退出码。
- 解决：后台任务先 `mkdir -p` 落盘目录，退出码经 `ec=$?` 显式捕获，且以产物存在为准验收；教训：exit 0 ≠ 成功。

### P-096 Edge headless 静默失效：退出码 0 无产物，连仓库原管线都挂
- **关联任务**：T-102 ｜ 记录智能体：Agent_20261201201000
- **现象**：msedge --headless=new --screenshot 退出码 0、零 stderr、无截图文件；
  make_ico.py 与临时脚本全部无产物，dump-dom 也空
- **原因**：Edge 自动更新/策略/启动加速驻留后，headless 调用被驻留实例拦截（本机当前状态）
- **解决**：make_ico.py 加 resvg 回退（Edge 先行、uv 临时环境兜底）。教训：**外部工具链
  依赖必须带产物校验与备用后端，否则静默失效卡死整条管线**

### P-095 混合行尾下 node 字符串手术把源文件改损坏
- **关联任务**：T-101 ｜ 记录智能体：Agent_20261201201000
- **现象**：node 连续 slice/replace 搬移函数体后 DshProvision.cpp 行数翻倍、include 块被复制
  进文件中部，编译报成串语法错
- **原因**：文件 CRLF/LF 混合，字符串定位与拼接按单一行尾假设进行；内容前缀边界校验在
  `\r` 后缀下失配，错误越滚越大
- **解决**：git checkout 恢复单文件，全部结构改动改用 Edit 工具重做。教训：**结构性编辑走
  Edit 工具或行号索引切割并先做字节级边界校验；node 字符串手术只用于无结构风险的整词替换**

### P-094 QLatin1String 装中文永不命中：比较静默失效
- **关联任务**：T-101 ｜ 记录智能体：Agent_20261201201000
- **现象**：迁移比较「旧标题 == QLatin1String(含中文)」恒 false，标题不被改写，测试抓出
- **原因**：QLatin1String 是 Latin-1 语义，中文字节被当西文逐字节比对，与 UTF-8 解码的
  QString 永不相等（静默无警告）
- **解决**：含中文字面量一律 QStringLiteral。教训：**QLatin1String 只装 ASCII；凡字面量
  含汉字选 QStringLiteral**

### P-090 Git Bash `cmd //c start ""` 空标题参数被吞 → GUI 没拉起反挂 120s（原记账 P-085，二次撞号终编 P-090）
- 关联任务：T-094 ｜ 记录智能体：Agent_20261201111830
- 现象：`cmd //c 'start "" "<exe路径>"'` 超时 120s，GoodyBox 进程未起。
- 原因：Git Bash 吞掉空串参数，start 把 exe 路径当窗口标题，开了空 cmd 等输入。
- 解决：GUI 拉起改 `powershell Start-Process -FilePath … -WorkingDirectory …`；教训：P-088 同族——Git Bash 直调 cmd 引号必拆，复杂参数走 PowerShell 或 .bat。

### P-091 Qt 6.8.3 QStyleHints 无 showIsReducedMotion 属性（原记账 P-087，二次撞号终编 P-091）
- 关联任务：T-095 ｜ 记录智能体：Agent_20261201111830
- 现象：减少动态探测写 `styleHints()->showIsReducedMotion()`，C2039 非成员。
- 原因：该属性 Qt 6.8.3 尚未提供，编译期才暴露。
- 解决：走 Win32 `SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION)`（windows.h 须 NOMINMAX/WIN32_LEAN_AND_MEAN 防宏污染）；教训：动效类系统语义优先查 Win32 权威开关。

> 更早热坑：P-083/P-084/P-088 → [handover/archive/pits-083-088.md](handover/archive/pits-083-088.md)
> 更早热坑：P-072~P-082 → [handover/archive/pits-072-082.md](handover/archive/pits-072-082.md)

> 更早热坑：P-054~P-061 → [handover/archive/pits-054-061.md](handover/archive/pits-054-061.md)

> 冷坑索引：P-001~P-020、P-024、P-026~P-027 → [handover/archive/pits-001-028.md](handover/archive/pits-001-028.md) ｜ P-008、P-021~P-023、P-025、P-029、P-031~P-035、P-038、P-039、P-046 → [handover/archive/pits-008-046.md](handover/archive/pits-008-046.md) ｜ P-054~P-061 → [handover/archive/pits-054-061.md](handover/archive/pits-054-061.md) ｜ P-062~P-071 → [handover/archive/pits-062-071.md](handover/archive/pits-062-071.md)

## 修改台账

> 维护智能体：Agent_20261117004800

> 更早台账（2026-11-01 ~ 11-20）→ [handover/archive/ledger-arch.md](handover/archive/ledger-arch.md)

| 时间 | 智能体 | 板块 | 操作 | 摘要 |
|---|---|---|---|---|
| 2026-12-04 21:0x | Agent_20261203163000 | 头部 / 历史(T-122) / 当前任务(T-122 块) / 台账 / core(CalendarTaskItem.ai+TodoScheduler 过滤+TodoProposal 新协议) / mcpserver(四改类工具提案制+reason 必填+ai 输出) / ui(渲染/面板/搜索滤 ai+TodoProposalDialog) / app(watcher 新信号+MainWindow 防抖弹窗) / app(AgentInboxModule kTodoPrompt 重写) / tests(todo 两用例重写+新用例) / requirements(需求单) / 本机(双树重链重启) | 用户需求+三批注：AI 待办带标记用户不可见；增删改弹窗裁决（ZCode 提问式逐条含原因：认可/保留/其他提示回注）；prompt 去倾向+防幻觉复核+判断用户完成（用户待办不删只提案）；批三侧栏两修同批 | 双树 0 警；ctest 117 全绿；生产重链重启；真实弹窗待整点触发验收 |
| 2026-12-04 19:4x | Agent_20261203163000 | 历史(T-121) / 踩坑(P-112) / 台账 / 细档(t121 诊断) | 用户问「待办管理为什么从没写过」：四源取证（wake.jsonl 51 任务/gah.db events/tasks.json/ini 开关）——①26 次模型调用失败（12-03 基线 400+12-04 401 key 发散）②成功 25 次全为只读判定（todo_add 全库调用=0）③12-03「新增 3 条」系幻觉完成（P-112，当时台账被误导） | 纯诊断零代码改动；候选动作（清 9 条过期档/放宽宁少勿滥/防幻觉校验）待用户裁决 |
| 2026-12-04 19:1x | Agent_20261203163000 | 细档(t120 §9 批三) / gah/web(.eti-bar z-index:2 压 hover 灰底 / 侧栏差异化 margin：组内 gap 1px、组间 16px) / 本机(测试侧车清场误杀生产侧车——看门狗补拉实证) | 用户复验两连：①悬停灰底盖住蓝条（条在 DOM 前列被后绘制项背景压住）→ z-index 提层；②分组间距无层级 → 组内紧凑/组间拉开的差异化 margin | 浏览器实证：MCP 项 hover 灰底+蓝条共存；截图底部重复文字经 DOM 探查证实为 IAB 截图合成残影（页面无此元素，勿据截图改 DOM）；纯 web 改动刷新即生效 |
| 2026-12-04 18:3x | Agent_20261203163000 | 细档(t120 §8/§9) / ui(SettingsDialog QSS 选中唯一化+ElasticNavIndicator 收编 fluent::) / gah/web(Fluent 暗色 token 对齐+交叉淡出 retireView+ETI 联动色) / 本机(重链重启 4444+测试侧车清场) | 用户三连反馈批二：①原生设置双高亮根修（QSS selected 行底+静态左条退役，弹性条唯一指示）②网页「消失再出现」根修（取证排除条本身——轨迹连续；真凶=旧页瞬隐+新页透明淡入空窗，改交叉淡出叠层驻留 160ms）③网页风格对齐软件设置（:root 整组换 Fluent dark token+硬编码色全量替换+Segoe UI Variable）④复用收口（减少动态探测调 fluent:: 单一出处） | 浏览器复验：Fluent 配色截图+蓝条唯一高亮+交叉淡出采样（80ms 旧页 0.28 驻留新页同屏）；build 0 代码警告 ctest 116 绿；生产重链重启 |
| 2026-12-04 17:4x | Agent_20261203163000 | 头部 / 快照(五处 T-120 口径) / 历史(T-120) / 当前任务(T-120 块+六块 12-02 老验证块归档 current-superseded-1202) / 踩坑(P-111) / 台账 / mcpserver(九模块拆分+McpModules+改名别名) / app(GahModule 迁移+GAH_MCP_DIR+gahOpenView / SettingsDialog 跳转卡+ElasticNavIndicator / Settings config 优先 / AppServices 槽) / gah(config v2+McpHub+provider 热更新+新端点+web 侧边栏/ETI/智能体页/MCP 页) / tests(domain_tests 模块组+mcp/gateway 用例) / requirements(需求单) / 本机(双树重链+旧 server exe 删+重启恢复) | 用户五项裁决+弹性侧划线追加：网页三分区侧边栏/智能体设置全量上网页（config.json 唯一真源热生效）/MCP 真拆 9 模块 exe/打开文件夹根修/双端弹性侧划线；T-119 的 INI→config 联动退役 | vitest 106 绿+typecheck 干净；双树 0 代码警告 ctest 116 绿；浏览器 E2E 全过（弹性条几何/热操作端到端）；主档 455/500 |
| 2026-12-04 15:5x | Agent_20261203163000 | 历史(T-119 追加去抖) / app(GahModule m_cfgSyncDebounce 3s) / 本机(重链重启 2104——--quit 净退二次实证) / git(一笔) | 用户批注确认「修改即保存」语义（即时保存 2026-11-19 起即设计）——顺手修逐字输入连发热重启的抖动隐患（3s 去抖合并） | 重链重启 2104；config.json 保持 glm | 用户四条验收反馈：GLM 401 根修（智能体页从没写过 GAH config.json，ini 与 GAH 档发散——联动重写+热重启，生产已收敛 glm）/设置非模态（exec 挡应用级窗口+截图 overlay 两案同根）/监控卡顿红线检查合规+探针取证方案（909ms 泵停摆实证但需监控开启复现归因） | 16:00 整点任务为 GLM 修复验证点；测试连接成功≠GAH 侧生效（ini 直测 vs env+config） |
| 2026-12-04 11:2x | Agent_20261203163000 | 历史任务(T-118) / 头部 / 台账 / ui(CalendarTodoPanel m_descScroll+wheel 分流+绘制平移) / git(一笔) / 本机(重链重启 34592) | 用户报代办卡片简介超 4 行滚不到底：展开简介块内滚动在 T-100 编辑下沉重构时丢失（wheelEvent 只滚列表+圆角裁剪裁掉超出）——补按条目键的块内偏移（wheel 落简介视口且超高即驱动偏移，mutateItems 重置） | build-check 0 警 ctest 绿；生产重链；待用户双击格子实测滚轮 |
| 2026-12-04 11:3x | Agent_20261203163000 | 历史(T-118 追加) / ui(简介视口 IntersectClip) / app(GahModule m_shuttingDown 闸+main 双实例弹窗后置) / 本机(重链重启 19136——--quit 一次净退=闸生效实证) / git(一笔) | 用户截图报简介与标题文字重叠——偏移上移需视口相交裁剪；重链时 --quit 卡死取证=反装配中补拉竞态（waitForFinished 派发点复活侧车）+双实例弹窗 qFatal，两处小修 | 生产重链（exe 11:30>源码 11:29）；卡死实例未强杀自解，强杀路径未动用 |
| 2026-12-03 18:4x | Agent_20261203163000 | 历史任务(T-116) / 头部 / 台账 / core(agentharness CRON 五段解析器+dueScheduledTasks CRON 口径) / app(AgentInboxModule overrides Cron 键+旧数字键兼容) / gah(cron cronValid+overrides 迁移+builtinSet 校验 / web 溢出修复+双层提示词+文档流+思考强度+对齐+open-dir+撤删) / tests(domain_tests CRON 组+gateway 用例) / git(一笔) / 本机(重链重启 35624+侧车 30980) | 用户九条验收反馈逐条落地：溢出 bug 根修（[hidden] 被 display:flex 压过）/三件套 CRON 化（权威仍在 GoodyBox，协议扩 Cron 键）/AI 回复全宽 markdown 文档+工作秒数/思考强度逐商映射热切换/提示词双层人格锁定/开关对齐/打开文件夹/撤消息删除 | build-check 0 警 ctest 绿+vitest 106 绿+scratch E2E；生产重链（exe 18:39>源码 18:33） |
| 2026-12-03 18:1x | Agent_20261203163000 | 历史任务(T-115) / 头部 / 当前任务(批次合并块) / 台账 / requirements(gah-web-v2 需求单) / gah(loop toolEnabled+main web-state/七提供方+server 十端点 / web 整页重构七栏目) / tests(gateway 管理面用例) / git(一笔) / 本机(重启 36644+侧车 33912——gah 改动无需重链 exe) | 用户口述七栏目全面需求（选择题跳过→四条推荐项代决，需求单记明可推翻）：对话 DSH 风格/删任务页（提问迁收件箱卡）/上下文管理（删注入）/技能/MCP 逐项开关/提示词编辑；scratch 浏览器 E2E 七栏全过 | vitest 106 绿；web-state.json 重启保持；AI 建任务暂由 schedule_wake+待办承担 |
| 2026-12-03 17:2x | Agent_20261203163000 | 历史任务(T-114) / 头部 / 台账 / requirements(需求单落盘) / gah(main runEvents 读 DB+删内存环+runtimeSnapshot+压缩回信补抓 / server GET /runtime / web 模型输出渲染+运行时面板) / tests(gateway runtime 用例) / git(一笔) / 本机(重链重启 6808+侧车 35916) | 用户批注「看不到对话过程/要展示 skills·MCP·提示词·上下文」：时间线改读 gah.db（内存环重启清零=根因）、assistant-message 按「模型输出」文本渲染、GET /runtime+运行时面板四块信息；scratch 浏览器 E2E 全过（9 行对话过程） | vitest 106 绿；AGENTS.md 每次现读 32KB 同口径；usage 只记最近一轮；runtime 面板已随 T-115 撤除分拆 |
| 2026-12-03 17:1x | Agent_20261203163000 | 历史任务(T-113) / 头部 / 台账 / ui(SettingsDialog buildSearchPage 独立成页+导航 8 项) / git(一笔) / 本机(重链重启 17360+侧车 18660) | 用户报「全盘秒搜菜单放错地方」：T-097 曾把引擎设置组收进快捷键页——移出独立成页（活动监控后第 6 位），键位录入不动；build-check ctest 绿+生产重链 | 待用户打开设置页过目新导航 |
| 2026-12-03 17:0x | Agent_20261203163000 | 历史任务(T-112) / 踩坑记录(P-110) / 头部 / 台账 / ui(CalendarTodoPanel 分隔线归位 kInputBlockH) / git(一笔) / 本机(重链重启 34536+侧车 30128) | 用户报代办面板底部灰线：截图像素取证定位=H-46 旧单行分隔线透过半透明简介编辑器显形（T-100 两行改版漏搬）；一行归位+build-check ctest 绿+生产重链（exe mtime 复核 P-103 口径） | 待用户双击日历格子目测确认；bat 中文注释炸档教训入 P-110 |
| 2026-12-03 16:5x | Agent_20261203163000 | 历史任务(T-111) / 移交备忘①(ini 口径刷新) / 头部 / 台账 / 本机(--quit→ini 清理→重启 26232+侧车 31680) / git(docs 一笔) | 用户问「设置页为何残留旧安装目录路径」：取证 D 盘已清+源码零命中，脏值=11-30 原样复制的 ini 携带的旧默认值（隐患：贴图 mkpath 会复活该目录）；删 [pin] saveDir（回落默认）+死键 [dsh] ballPos，重启实证零残留 | 升级链用户同款存量值候选修（待用户裁决）；temp_scripts 遗留 relay 脚本均系历史已执行件 |
| 2026-12-03 16:4x | Agent_20261203163000 | 台账/历史/坑区（存量压实） | 主档 537→416 行：T-104~T-106 原文剪切 → tasks-104-106.md；P-083/P-084/P-088 → pits-083-088.md；台账 62 旧行 → ledger-arch.md（机械搬移零改写，主档各留一行索引） | 归档分册只增不改；主档回到 500 行预算内 |
| 2026-12-03 16:3x | Agent_20261203163000 | 头部 / 历史任务(T-110) / 当前任务(T-110 块) / 台账 / gah(server /inbox 过滤分页+web 筛选分页条+gateway 用例) / git(本笔) / 本机(杀侧车 21184→看门狗补拉 26548) | 用户确认 T-109 交付状态（CRON CRUD+本地库均落地，口径=任务定义在 user-tasks.json）+批「收件箱做分页条件查询」：/inbox 四维过滤+page/pageSize+active 置顶，web 管理系统式筛选条/分页条；scratch 实例浏览器 E2E 全过 | vitest 105 绿；生产侧车新代码运行；距 17:00 整点任务窗口充足 |
| 2026-12-02 18:4x | Agent_20261202122000 | 当前任务(A 级销账) / gah(episodes 分集/spill 兜底/agents-seed 预置/config/chatIdleMinutes/loop spillDir) / git(f0ff89e) / 本机(重启 GAH+AGENTS.md 落盘实证) | A 级修复①②⑤：对话 idle 分集归档（归档不压缩）/单轮超窗 spill 同轮重试/AGENTS.md 预置（六域+双禁令+记忆纪律）；真机 AGENTS.md 落盘实证 | vitest 73 绿；遗留仅 ④session 端点组按需再落；GAH 24340 全修复版运行中 |
| 2026-12-03 11:2x | Agent_20261202122000 | 踩坑记录(P-108) / gah(prompt currentTimeLine+loop systemPromptOverride+main per-run 装配) / tests(prompt 时刻注入) / git(745b5a2+本笔) / 本机(重启 GAH 12536) | 用户报「监控开了但 MCP 查无内容」：agent 幻觉日期查 2026-02-14（非今天）——提示词缺权威时钟，每轮装配 currentTimeLine 修复；另答疑 MCP 边界（跨围栏读写必须走域工具=审计/打码/协议一致，不做裸 fs） | vitest 88 绿；监控数据正常记录（今日 textlog 74K）；12:00 起观察日报产出 |
| 2026-12-03 10:3x | Agent_20261202122000 | 踩坑记录(P-107) / 当前任务(观察期事件二) / gah(sanitize 净化器+loop 装配净化+compaction 边界修复) / tests(sanitize.test 四组+边界回归) / git(eb04cd3+本笔) / 本机(重启 GAH+治愈验证) | 定时归纳 wake 400 根因修复：压缩基线带毒（悬空 tool）三层修复（净化器/装配净化/边界回退+基线净化双保险），治愈验证用生产中毒会话真实副本真机跑通 | vitest 87 绿；GAH 21000 带修复运行；每小时任务恢复 |
| 2026-12-03 15:0x | Agent_20261202122000 | 头部 / 双历史头去重 / 历史任务(T-109 结算) / 当前任务(T-109 三批块) / 台账 / requirements(需求单落盘) / git(批1-3+docs 多笔) / 本机(重链重启+CRON E2E) | T-109 三批收官：①收件箱增删查（多选批量删 tombstone+每条目工作流时间线，动态页删除）②node:sqlite 本地库+结构化过滤/SELECT 白名单查询 ③自动化任务第四视图（内置间隔可调文件协议+用户自定义 CRON 五段零依赖解析器）；CRON E2E 真机 PASS | vitest 104 绿；domain_tests 绿（间隔/月报时刻用例）；需求单 requirements/20261203-inbox-cron-db.md |
| 2026-12-03 17:0x | Agent_20261202122000 | 当前任务(事件三终验) / 台账 / git(推送 d69477f) | 17:01 整点批次生产核验：activity_daily 传 2026-12-03（零幻觉）、agent 从真实活动推断 3 条待办+完成标记、日报 2686B 落盘——P-107/108/109 三连修复闭环，自动化全链真数据运行 | 生产树（GoodyBox+GAH 21184）运行中；观察期继续 |
| 2026-12-03 16:1x | Agent_20261202122000 | 踩坑记录(P-109) / 当前任务(观察期事件三) / app(AgentInboxModule 日期字面注入) / tests(domain_tests 间隔用例补提) / git(c2aaa55+本笔) / 本机(归档中毒时间线+重链重启) | 用户报「监控开了但日历无【有记录】」：取证链=监控在录→P-108 时钟已注入但模型仍模仿历史旧日期 2026-02-14（P-109 历史污染主导）；修复=三件套 prompt 字面日期注入+中毒时间线归档重开生 | build-check 0 警 ctest 绿；17:01 整点后台验证中 |
| 2026-12-02 22:3x | Agent_20261202122000 | 踩坑记录(P-105) / 当前任务(观察期事件) / app(main+MainWindow 退出留痕) / 台账 / git(一笔) / 本机(重启恢复服务) | 用户报「程序报错退出」：取证 Explorer 22:26 崩溃（WER 实锤）+GoodyBox 静默退出（零痕迹，根因未定，候选 P-080 家族/外壳先崩级联/清尾时序巧合）；P-105 入档，退出路径可观测化（事件循环 rc+反装配留痕→qt 日志） | build-check 0 警 ctest 绿；服务已重启恢复；再发生按留痕定位 |
| 2026-12-02 18:2x | Agent_20261202122000 | 当前任务(架构核对 A 级挂账) / ui/agent(失焦即收) / app(孤儿杀树) / git(0cde46a) / 本机(重链重启) | 架构核对：蓝图逐条比对实现——核心链路全对齐（五层装配/三视图/幂等投递/压缩 v1/围栏审批），5 项 A 级缺口挂账（chat 分集/spill 兜底/mcp_server 孤儿已修/session 端点/AGENTS.md 预置）+5 项 B 级已声明偏差；当场修 2 处 C 级 | build-check 0 警 ctest 绿；生产树重链运行中 |
| 2026-12-02 18:1x | Agent_20261202122000 | 当前任务(自动化节拍答疑+幂等修复) / 台账 / core(wakeRequestBody dedupKey) / app(AgentInboxModule 在途集合) / gah(/wake dedupKey+inbox 同键拒新+/status lastSchedule+web 状态条) / tests(域断言+gateway 幂等用例) / git(一笔) / 本机(重链重启) | 用户问「三件套自动化呢」→ 数据实证节拍正确（16:59 首启补跑/18:00 整点二跑/月报一日一次）但抓到月报 4 连跑真 bug——投递链无幂等：双端补 dedupKey（事件 id 贯穿）+在途集合防同拍重投+GAH 同键未完拒新入箱（完成态可再入）；/status+状态条补「上次自动化结论」可见性；空转根因=监控关（日报原料缺）已向用户说明 | vitest 66 绿；domain_tests 全绿；0 警；生产树幂等版运行中 |
| 2026-12-02 18:0x | Agent_20261202122000 | 当前任务(用户知情权批次) / 台账 / gah(memory 种子+status 端点+outbox 回复+web 状态条) / app(GahModule 队列摘要) / git(两笔) / 本机(重链重启+种子落盘实证) | 用户问「记忆为空+在哪看工作状态」驱动批次：memory 种子治第一印象、/status+web 状态条给「接下来干什么/干的怎么样」、manual/answer 回复自动 outbox 气泡闭环、设置页状态行加队列摘要 | vitest 65 绿；build-check 0 警；种子真机落盘实证；GLM/OpenAI key 实测暂缓（用户批注） |
| 2026-12-02 17:0x | Agent_20261202122000 | 头部 / 快照(dsh 流程段→GAH 段/目录含义/测试数 114) / 历史任务(T-108 结算) / 当前任务(真机一周观察块+A1~A6 对照) / 台账 / README(架构段 GAH 化) / scripts(perf_baseline --quit 化) / git(M3 两笔) / 本机(重链重启+三单 3/3+DSH 清场验证) | M3 收官+DSH 退役（用户裁决）：三件套接管（定时器权威回归 GoodyBox，调度纯函数+prompt 移植）/DshModule·DshProvision·ui_dsh 摘除/热键切 GAH/过渡组删；真机验证 3/3 done（监控关按纪律空转）+清场零残留；perf 361ms/969MB | vitest 61 绿；domain_tests 114 绿；build-check 0 警；生产树 M3 完全体运行中；真机一周观察期开启 |
| 2026-12-02 16:4x | Agent_20261202122000 | 头部 / 快照(模块十一+gah/ 条目+测试数 120) / 当前任务(T-108 M2 收官+待办五项) / 台账 / git(M2 五笔) / 本机(生产链验收+重链重启) | M2 交互闭环三段+入口补丁：三原语内核（chat 分集/task 状态机/question 回注/schedule_wake 延迟投递）/三视图单页/收件表发件箱换接（手动卡 Ctrl+Alt+G/排空批≤4/死信角标/outbox 节流气泡+sent 台账）；验收：预置事件→排空→agent 自排延迟唤醒→节拍投递→提醒+outbox 全链实证 | vitest 61 绿；domain_tests 120 绿；build-check 0 警；生产树运行中（侧车+三视图入口）；M3 待批 |
| 2026-12-02 16:1x | Agent_20261202122000 | 头部 / 当前任务(T-108 M1 收官+待办五项) / 台账 / git(五笔 M1 提交) / 本机(--quit→双树重链→M1 验收演示→正常拉起) | M1 内核完备四段：MCP 31 件域工具（SDK stdio+GAH_MCP_SERVER 注入）/围栏工具全套+审批 seam（卡片钩子留 M2）/压缩 v1（先落盘后浓缩+折叠重置，修 systemPrompt 断线真 bug）/技能加载器（DSH 格式兼容）；M1 验收：真模型调 goodybox_system_info 全链过、31 件接入行实证 | vitest 51 绿；build-check 0 警 ctest 绿；生产树侧车带域工具运行中；M2 待批 |
| 2026-12-02 15:4x | Agent_20261202122000 | 头部 / 当前任务(T-108 追加设置页重写) / 台账 / settings(Settings gahKeepAlive+Dialog 整页重写+翻译页说明) / app(AppServices 双槽+GahModule 接线) / git(本笔) / 本机(--quit→重链→重启 GAH 补拉实证) | 设置页跟进 GAH：「DeepSeek Harness」页整页重写为「智能体」页（用户三档选重写档）——GAH 主键区（总开关/状态行/入口占位）+DSH 传统管线过渡组+翻译页 key 说明补「同供 GAH 管家」 | build-check 0 警 ctest 绿；重链后 GAH 看门狗自动补拉实证；页面观感待用户过目 |
| 2026-12-02 15:3x | Agent_20261202122000 | 头部 / 当前任务(T-108 真机验证+key 统一+划词翻译决议) / 踩坑记录(P-104) / 常用命令(--quit) / 台账 / 蓝图(M2 行补划词翻译决议) / git(两笔) / 本机(重链+探针验证+--quit 实测+正常拉起) / ini(translate 切 DeepSeek，不入库) | 用户两批注落地：①统一 key（translate=GAH 同槽 DeepSeek，翻译随之修复）②--quit 优雅退出 CLI（命名事件走托盘同链，实测连带收口 GAH）；真机 GUI 拉起链验证通过（先抓 P-104 源根层级 bug，修复重链）；划词翻译改走 Agent 记 M2 评估决议 | 生产树 ctest 绿；探针 run 全链过（hello.md 15:28 重写）；正常模式 GAH 看门狗补拉实证 |
| 2026-12-02 15:5x | Agent_20261202122000 | 头部 / 历史任务(T-107 入档) / 快照(模块清单九个+gah/ 目录含义) / 当前任务(T-107→T-108 M0) / 台账 / 归档(tasks-102-103.md) / git(两笔提交) | T-108 GAH M0 结算：gah/ 内核包（provider/loop/fs/会话/收件箱/gateway/prompt，vitest 28 绿）+GahModule 接线（拉起/捕获/看门狗/探针气泡）+M0 演示全链通过；T-103/T-102 原文剪切归档 | build-check 0 警 ctest 全绿；真机 GUI 拉起待验证（key=translate/apiKey 失效）；主档 ~453/500 |
| 2026-12-02 16:4x | Agent_20261202122000 | 当前任务(T-107 补上下文模型行) / 台账 / design(blueprint §2.5 上下文管理+§3.1 GoodyBox 模块组织) / assets(+gah-architecture.svg/png) / git(本笔提交推送) | 蓝图两问定稿：①上下文模型——五层装配+usage 压缩判据（0.8 触发/先落盘/保留 16%）②总体架构图出图（SVG 文字可编辑+PNG 孪生，三轮碰撞修正）③桌面能力按一等公民模块群入图（七芯片）入档 §3.1 | 图 1600×1290；蓝图 ~112 行；主档 491/500 |
| 2026-12-02 16:1x | Agent_20261202122000 | 当前任务(T-107 块改写路线 A) / 台账 / design(+agent-harness-blueprint.md，always-on-refactor-plan.md 标 superseded) / git(本笔提交推送) | 用户批注推翻整装 DSH（只取内核语义、甩掉插件/工作区/自动任务）→三问三答裁决路线 A 自研 GAH；交互模型定稿「一个智能体、一条事件流、三视图（对话/动态/任务）」；provider 层多 API（GLM/OpenAI/云预设）；里程碑 M0~M3 | 蓝图 ~110 行；六决议全存活；DSH 过渡期保留可回退 |
| 2026-12-02 15:3x | Agent_20261202122000 | 当前任务(T-107 新块) / 台账 / design(+always-on-refactor-plan.md) / requirements(+20261202-personal-agent.md) / git(本笔提交推送) | T-107 立项：always-on 个人智能体——三路侦察（always-on 文系六篇/DSH API 面/代码盘点）综合成 16 条重构清单 P0/P1/P2，含网关调用清单、收件表 schema、审批口径风险与交接铁律；待用户批准执行 | 计划文档 ~160 行交接级；六决议 D1~D6 全部落款 |
| 2026-12-02 13:1x | Agent_20261202122000 | 头部 / 快照(当前状态 build 句重写) / 当前任务(T-104 复验行+T-105/106 块头更正) / 踩坑记录(P-103) / 台账 / git(本笔提交推送) | 更正本智能体 12:2x 误记：12:20 拉起的 02:29 exe 不含会话清隐（特征扫描证伪，11:39「已编入」系误记）且抢锁致 t104b LNK1104；12:59 t104c 真重链 PID 25824 上线，清隐实测一拍归档 4 个、旧轮出清仅剩本轮 3 个 | 生产树 ctest Passed；三标记全中 |
| 2026-12-02 12:2x | Agent_20261202122000 | 快照(当前状态 build 句) / 台账 / 本机(例行拉起 PID 32480+sidecar PID 11232) | 例行重启：fetch 确认本地=远程最新（2c2e96c 纯文档），exe 未重建直接 PowerShell 拉起；sidecar 由 DshModule 自动接管，3080 冷绑定约 2.5 分钟就绪（旧启动日志 11:15 的 EADDRINUSE 为 relay_t104b 时代旧事，勿误读）【13:1x 更正：本次拉起的 exe 不含清隐且阻断重链，见上行与 P-103】 | 3080 监听验证；mcp_server 按需拉起（新形态口径） |
| 2026-12-02 11:39 | Agent_20261202002700 | 快照(当前状态 build 句) / 当前任务(真机块头更新) / 台账 / 本机(build/Release 重链 4c47d13 合并产物+PowerShell 拉起 PID 14364) | 终态重链：网页版 DSH+会话清隐+T-106 运行 #3 全部编入，用户托盘退出触发；relay_t104b 先行的 node 链由 DshModule 孤儿接管，mcp_server 转按需拉起（新形态口径） | 生产树 ctest 116 全绿；剩余交互验证交用户 |
| 2026-12-03 01:1x | Agent_20261203004000 | 当前任务(可观测性批次) / gah(obs 新模块/gateway /inbox·/obs·replay/web 四视图/outbox 失败件/main 接线) / src(ui SettingsDialog apiGroup 移驻智能体页) / 未提交 | GAH 可观测性：收件箱视图+统计落盘回放+明细展开+三件套失败托盘气泡；「大模型 API」移驻智能体页 | vitest 82 绿；test key 冒烟端到端实证（/obs 计数/落盘/replay=0 全中）；未 commit |
| 2026-12-03 01:2x | Agent_20261203004000 | 本机(GoodyBox.ini translate/apiKey 空键修复→test key 写入+重启) / 运行位(侧车 PID 36512) | 三件套 01:00 双 401 根因=ini apiKey 空（失败提醒链实战首秀：outbox 双失败件 01:00:32 已气泡送达）；key+deepseek-v4-flash 直测 200 通 | 下拍三件套 02:00 望转绿；用户 test key 仅存本机 ini（不入库不入包） |
| 2026-12-03 01:2x | Agent_20261203004000 | gah 随包分发(5fd7bed) / src(GahModule gahNodeExe 三级) / temp_scripts(pack_gah_runtime) / packaging(包 71→94MB) / P-106 新坑 | GAH 随包：随包 node 优先 + gah 源/生产依赖铺进 Release；安装包重出并核验入包 | 真机侧车走 gah-node/node.exe；ISCC 全中；未发 GitHub Release |
| 2026-12-03 01:2x | Agent_20261203004000 | release(v0.6.1) / CMakeLists+iss 升版 / temp_scripts(gh_release) / Release 上线 | v0.6.0 标签在旧提交不改写，升 0.6.1 发正式 Release：tag v0.6.1 + 安装包 93.4MB 上传，update 链恢复 | API 核验 draft=false/asset uploaded；0.5.1 用户将收到更新提示 |
