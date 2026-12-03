# 项目交接文档

> 本文档由 AI 维护，用于任务交接。主档 ≤ 500 行，旧条目见 docs/handover/archive/（按编号按需检索，不通读）。
> 最后更新：2026-12-03 16:3x（**T-110 收件箱分页条件查询**：GET /inbox 四维过滤（状态/来源/时间窗/文本包含）+page/pageSize 切片（active 置顶·终态最新在前·total/page/pageSize）；web 筛选条+分页条（管理系统风格，条件变更即查）；vitest 105 绿+scratch 浏览器 E2E 全过；生产侧车已重启生效 PID 26548） · Agent_20261203163000

## 项目快照

> 维护智能体：Agent_20261116165900

- **项目名称**：GoodyBox（T-086 定名；前身线：MySnipaste → Snipaste → GoodyBox；T-101 全库与数据身份统一洗名）
- **一句话描述**：Windows 全局实用小工具箱（常驻托盘、热键唤起、功能模块可拔插）——当前内置区域截图 + 本地离线 OCR（RapidOCR）+ 大模型翻译（OpenAI 兼容 / Anthropic 双协议）+ 贴图 + 活动监控（键入/时间线/OCR 快照本地日志）+ GAH 自研智能体管家（T-108：always-on 侧车 + 三视图 + MCP 31 件域工具）+ 桌面日历与代办提醒（T-054/T-088，照搬 E:\rlqd 注入机制）+ 收纳盒（桌面图标整理）+ 全盘文件秒搜（T-093，Everything 式 Alt+Q），持续新增小工具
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
  - GAH 流程（T-108，M3 起 DSH 已退役）：GahModule 宿主——系统 node（≥24）拉起 gah/ 侧车（GAH_HOME=%LOCALAPPDATA%/GoodyBox/gah 独立家），stdout 捕获「gah gateway: <url>?token=」行，60s 看门狗+pidfile 孤儿收口；**凭据经环境变量注入不落盘**（DEEPSEEK/GLM 双名同值=translate/apiKey，用户决议同源）；**Ctrl+G 唤起三视图**（对话/动态/任务，浏览器），Ctrl+Alt+G 手动指令卡派活；agent 收件表（%LOCALAPPDATA%/GoodyBox/agent/inbox.json）60s 排空批≤4 投网关 /wake，失败退避 1m/5m/15m 三次进死信→托盘角标（D3）；发件箱 watcher（gah outbox/→防抖→安静时段+日上限节流→托盘气泡→sent/ 台账）；**三件套 GoodyBox 定时器接管**（每小时记录归纳/每日月报探查/每小时待办管理，判定纯函数agentharness::dueScheduledTasks，lastFired 持久 bookmarks 防重跑，prompt 模板唯一归属 AgentInboxModule常量区）；agent 经 goodybox_mcp_server（GAH 拉起，31 件域工具）写 digest 约定路径，桌面日历消费链不变；DSH 残留进程启动 5s 后台 sweep 清场（@deepseek-ai 标记认亲，已实测零残留）
  - 标注数据模型与渲染在 `core/annotation`（AnnotationCanvas / AnnotationItem / AnnotationPainter），UI 工具在 `ui/capture/tools`（ToolBase + ToolFactory + 各工具类）
- **目录含义**：
  - `src/main.cpp` — 程序入口
  - `src/app/` — 应用外壳（组合根）：MainWindow（托盘 + 模块装配）+ `IFeatureModule`/`FeatureRegistry`/`AppServices` 基础设施；CMake 目标：`goodybox_app_infra`（基础设施，可执行与测试共链）+ `goodybox_module_<id>`（每功能模块一个静态库，含其界面库）+ 聚合 `goodybox_modules`（T-036 起「拔插=删一个目标」字面成立）
  - `src/app/modules/` — 功能模块（capture 截图 / pin 贴图 / selectionTranslate 划词翻译 / activitymonitor 活动监控 / dsh 后台服务 / calendar 桌面日历 / box 收纳盒 / search 全盘秒搜 T-093），各自自包含
  - `src/core/` — 核心域静态库 `goodybox_core`（annotation 标注模型与渲染、box 收纳盒域、calendar 桌面日历域（农历/节气/节日、布局命中、任务与设置 JSON 存储，T-054；**代办提醒调度纯逻辑 TodoScheduler，T-088**）、capture 多屏捕获与窗口检测、hotkey 全局热键与全局鼠标钩子、monitor 活动监控（键盘钩子/文本镜像/输入状态机/前台跟踪/OCR 快照管线/UIA 取文与剪贴板流/JSONL 存储，T-045/T-047/T-066）、ocr OCR 服务、paths 路径单一出口（P1-1）、**search 全盘秒搜域（T-093：FileIndex 内存索引/SearchQuery 解析与纯匹配/UsnJournal $MFT 直读+USN 增量/SearchEngine worker 引擎/SnapshotSearcher MCP 免线程查询器）**、settings 设置、translation 翻译与划词翻译、update 自动更新（Release 检查/下载器/静默装编排，T-077））；旧 assistant Goody 助手域已随 T-074 删除批退役
  - `src/ui/` — 界面层按功能分库：`goodybox_ui_theming`（T-069 Fluent token 底座：FluentTokens/fluentTheme 明暗双套+通用 QSS 生成器+applyFluentWindowChrome，**全部 UI 配色唯一来源**，新窗口接法见 FluentTheme.h 头注释）/ `goodybox_ui_capture`（截图画布+工具栏+OCR 面板）/ `goodybox_ui_pin`（贴图窗口）/ `goodybox_ui_translate`（划词翻译卡片）/ `goodybox_ui_settings`（设置对话框：T-069 起左导航+SettingCard 分组卡片+ToggleSwitch，即时生效），`goodybox_ui_dsh`（T-083 安装向导 DshSetupWizard；悬浮球三件已退役，库名沿用）/ `goodybox_ui_calendar`（桌面日历：共享内存画布/渲染器/宿主控制器/**代办面板 CalendarTodoPanel + 提醒弹窗 TodoAlertDialog**，T-054/T-088）/ `goodybox_ui_box`（收纳盒：BoxPanel/渲染器/调整覆盖层）/ `goodybox_ui_search`（T-093 全盘秒搜：Spotlight 迷你搜索框 SearchWindow，引擎在 core/search）/ `goodybox_ui_shared`（DesktopSurfaceHost 贴壁纸表面宿主等；DesktopStack Z 序协调器已随球退役），聚合为 INTERFACE 目标 `goodybox_ui`
  - `src/mcpserver/` — dsh 能力桥：MCP stdio 协议 exe `goodybox_mcp_server`（工具前缀仍钉 `goodybox_*`，见移交备忘⑦；McpTools 纯函数库可单测 + McpToolsDomain 24 件域工具（T-088 增代办域 5 件、T-093 增全盘秒搜 1 件 goodybox_search_files，注册表单表追加），由 dsh mcp-manager 经 stdio 拉起，T-074）
  - `src/hook/` — 桌面日历 Explorer 注入 DLL 源码 `calendar_hook.cpp`（纯 Win32，CMake 目标 `goodybox_calendar_hook` → `GoodyBoxCalendarHook.dll` 与 exe 同目录，T-054）
  - `tests/` — QtTest 域逻辑单元测试（ctest 运行，`SNIPASTE_BUILD_TESTS` 默认 ON；120 用例含 agent 收件表纯函数四组）
  - `src/resources/` — qrc 资源与图标：`app_icon.svg` 为应用图标源文件（「破框而出」设计，托盘/窗口图标直接引用，见 T-026）；`icons/` 为 24×24 工具条线性图标（svg）
  - `scripts/` — 第三方依赖一键下载脚本（install_qt.py / install_rapidocr.py / install_zxing.py / **install_dsh.py（T-104：Node 24 + @deepseek-ai/dsh CLI，网页 DSH 运行时）** / install_webview2.py / pack_dsh_runtime.py；install_paddleocr.py 为旧引擎遗留备查），走本机代理 `127.0.0.1:17890`
  - `gah/` — GAH 智能体内核（T-108：Node/TS 零运行时依赖，Node≥24 原生跑 TS；provider/loop/tools(围栏+ask_user+schedule_wake)/mcp(31 件域工具)/session/gateway(chat·task·question·wake·feed·events)/compaction/skills/prompt 分层 + web/ 三视图单页 + vitest 61 用例；家目录 %LOCALAPPDATA%/GoodyBox/gah，与 DSH 并存互不触碰；凭据只经环境变量注入不落盘）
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

### T-106 /optimize 运行 #3：余量精读四批（回归修复+core 修复+测试补强+UI 重构）
- **执行智能体**：Agent_20261202002700
- **结果**：✅ 4 批全验收零回滚，提交 `1555546`（28 文件 +726/−288，未推送）：6B 回归修复（空标题提示重入残留→单飞定时器+成员基线；Esc 透传语义；descLines 排版缓存；downloader 父挂 progress；搜索首行选中）｜ core 修复（日历 12/25「圣诞夜」→「圣诞节」含断言同步、IconService.retainOnly 缓存收口防膨胀+占位块、SnapshotOcrPipeline 注释失真）｜ +4 用例 116 全绿（OCR 响应解析/翻译响应提取/划词轮询决策/图标 alpha 归一四处抽纯）｜ UI 等价重构（editSheet 收编 FluentTheme 双模板逐字节、日历字体族 12 处收敛、热键三链 kHotkeySpecs 表驱动）；降级 16 项复审：可动手 4 条已做、维持 3 条、关闭 1 条
- **相关坑**：P-102 ｜ 台账：[docs/optimization/ledger.md](optimization/ledger.md)（运行 #3 节：逐批明细、过滤记录、续接入口）

### T-105 /optimize 运行 #2：全域优化八批（测试+引擎+存储+MCP+UI+文档）
- **执行智能体**：Agent_20261202002700
- **结果**：✅ 8 批全验收零回滚（批 2 修改代理协议中断一次，主审接跑自测后照常独立验收），提交 `7e6fc52`（42 文件 +2358/−693，未推送）：+19 用例 93→112 全绿；秒搜引擎 5 缺陷（noUsn 活锁/整表回写/V2 越界/size UB/多点区间）、析构挂死 2s 上限、坏档 .bad 留证、DshProvision 坏档不覆写+种子标记后置+升级链去重 −18 行、MCP 协议帧抽纯+截图临时文件保留 10 张+日历外观字段、UI 三处失真文案+死 API+失败红字+空标题反馈+索引状态轮询+减少动效收编 FluentTheme；handover 484→316 压实、README 19 处修正
- **相关坑**：P-101 ｜ 台账：[docs/optimization/ledger.md](optimization/ledger.md)（运行 #2 节：逐批明细、降级 16 项、待决策 11 项、运行 #3 续接入口）


### T-104 DSH 网页版形态：桌面端退役改 sidecar+浏览器（全链纳管）
- **执行智能体**：Agent_20261202014500
- **结果**：✅ 双层根因（P-097 junction 悬空 + P-098 会话旧身份戳）。①内部 DSH
  重装 tools/（install_dsh.py 相对路径，Node 24.23 + @deepseek-ai/dsh@0.2.2-rc.5；
  npm 树缺 monorepo 工作区包——junction 按旧布局 204 链逐名复刻，react 等
  前端栈为构建期依赖已预构建、运行时不需要）；②托管家 %LOCALAPPDATA%/
  GoodyBox/dsh 单层（用户裁决「DSH 全部纳管」）：storages/sessions/profiles
  全量迁入 + web profile MCP patch；③会话身份戳修复（zstd 解压 PopTools→
  GoodyBox 同长替换 130 处归位，历史零损失）；④产品代码：Paths::dshHome
  托管家口径 + DshModule 持有 sidecar QProcess（DSH_HOME 注入/
  setCreateProcessArgumentsModifier CREATE_NO_WINDOW/stdout 捕获带 token
  URL），Ctrl+G 开浏览器、60s 看门狗静默补拉恒 --no-open、孤儿接管重建、
  连退 shutdownOurWebDsh 先母体后 server；patch 改 profiles/web；⑤实测网页版
  全图激活+投递冲出+免重登录；终版接力自动完成（清宿主→删 ~/.dsh→重链→
  拉起；冷启动穿 junction 绑定可达数分钟，路径认亲防重复拉起）；build-check
  0 警 ctest 全绿，commit d640460
- **相关坑**：P-097/P-098 ｜ 需求：[requirements/20261202-dsh-web.md](../requirements/20261202-dsh-web.md) ｜
  本条自足（接力脚本 temp_scripts/relay_t104.sh）
  。**追加（2026-12-02，用户反馈会话堆积 + 裁决「agent 删自己不可能，产品侧删上一轮」）**：
  会话清隐落地。转录实锤 agent reasoning 原文「no tool for that」——prompt 的
  「删除本会话」指令不可执行，非不遵从（P-099）；网关协议实测破译（token 换
  cookie 303 + POST /api/<endpoint> typert 信封）；DshModule::prunePreviousRunSessions
  看门狗每拍两阶段自动归档上一轮投递会话（workspace/archiveSession，候选=
  sessionIds∩调度引用集−已归档−置顶−本轮在用，≤4/拍，401 重认证自愈，
  QNAM+CookieJar 异步零阻塞）；积压 18 会话一次性清理 18/18 OK（含空壳投递
  残件）；relay_t104b 挂起等托盘退出重链；commit 01be68e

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

**T-110 收件箱分页条件查询（✅ 已落地+生产生效 2026-12-03；待用户 web 实测）**
- GET /inbox 过滤分页（服务端切片+total，wake 队列镜像口径含待执行/延迟投递条目）；web 筛选条（状态/来源/时间快捷档 今天·近7天·近30天/文本包含/重置）+分页条（每页 20/50/100、共 N 条、第 x/y 页、上下页）
- 待用户逐项：Ctrl+G 打开四视图收件箱，过一遍筛选与翻页（真实数据量下的观感；生产侧车 16:26 起已是新代码）
- 口径备忘：gah.db /query（类 SQL 高级查询面）未动；自动化任务**定义**仍在 user-tasks.json（sqlite 只落执行记录 runs/events）——用户问询已确认此口径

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

**T-104 网页版 DSH 真机验证（终版接力已完成：清宿主→删 ~/.dsh→build/Release 重链→新版 GoodyBox 拉起 ✅；sidecar 由 DshModule 自动接管 ✅ 3080 监听 ✅ mcp_server 随启 ✅；会话清隐 relay_t104b 挂起等托盘退出——积压 18 已一次性清零 ✅）**
- 待用户逐项：①Ctrl+G → 默认浏览器打开带 token 对话页（首次冷启动绑定可达数分钟，属正常）；②设置页 dsh 文案为网页版口径；③下个整点三件套投递（schedule.json deliveredAt 推进）+ daily/ 出现当日 .md；④旧 ~/.dsh 已删，桌面端 exe 不再被拉起（如手动开它，跑的是无 patch 的裸官方端，与我们无关）
- 注意：浏览器旧标签（手动排障期开的 3080 页）token 已失效，关掉重开即可
- 13:0x 复验（Agent_20261202122000）：清隐真重链 12:59 生效——特征扫描三标记全中；13:00 三件套投递照常，旧轮次一拍出清，**UI 现仅剩当前轮 3 会话**；月报探查受「本轮在用」保护，明日 04:00 月报投递后才归档

**T-105/T-106 /optimize 运行 #2+#3 真机验证（已提交；真编入 = 12:59 relay_t104c 重链 PID 25824——11:39 拉起的是 02:29 旧 exe 未编入，误记见 P-103；生产树 ctest Passed；剩余交互验证交用户逐项）**
- T-105 待真机项：①改键失败红字/成功灰档；②空标题占位红 2s 反馈；③索引状态 1s 轮询；④系统关动画→开关/卡片直达终态；⑤提醒弹窗两行省略；⑥空简介占位变清晰；⑦关于弹窗与托盘启停/空盒文案；⑧秒搜多点区间与超大 size 报错；⑨重建期间仅脏卷落盘；⑩MCP「换云白主题/调透明度」生效
- T-106 待真机项：①日历 12/25「圣诞节」；②非编辑态 Esc 关面板（语义新增）/编辑态取消不关窗；③空标题连按回车占位 2s 必还原（回归修复）；④内容搜索回车直达首条；⑤收纳盒翻页内存有界+离开条目重现图标恢复；⑥快捷键页五键等价重构真机抽查
- 代码行为类已由 116 用例锁定（运行 #2 +19、运行 #3 +4）


**在途一：T-074 DeepSeek Harness 全量照搬（M0-M3 全部落码，待用户真机验收）**
- 验收手册 docs/20261122-t074-m3-acceptance.md 七项，待用户按步验收后结算（窗口形态以 T-078 后为准：唤起官方桌面端）；进度块全文 → [handover/archive/current-t074-progress-20261121-22.md](handover/archive/current-t074-progress-20261121-22.md) ｜ 相关坑：P-072/P-073/P-074/P-075

**在途二：~~T-078 M2 安装器编排~~ 已由 T-083 应用内安装向导替代（2026-11-30 结算，不再做）**
- iss 注释「本安装器不联网，桌面端改由 GoodyBox 应用内安装向导按需下载静默装」落字；悬浮球新形态用户另议；细档 [handover/t078_dsh_desktop_migration.md](handover/t078_dsh_desktop_migration.md)

**真机验证（T-100 追加 + T-100 + T-099 + T-098 + T-097 + T-093 已重链上线 ✅ 2026-12-01 21:20：提醒设置下沉输入区（提醒钮）/代办卡片只读化 + ✏ 回填编辑 + 输入区两行（标题 ≤10 字/简介 4 行）/设置导航滚动条根修/托管任务每次投递新建会话（target=new+默认工作区+跑完删会话，三钉死旧会话已清理）/双目标带热键设置页/全组合最高优先级钩子/Ctrl+T·Ctrl+Q 新默认/秒搜托盘撤项+设置组，新实例运行中、保活看门狗拉回桌面端 ✅、五卷快照全载 ✅；剩余交互验证交用户日常使用）**
- **已实机确认**：五卷快照（C 114MB/D 83MB/E 57MB/F 38MB 兼容模式 + G 357MB 全速）11:42~11:49
  落盘、新实例全载；G 盘 USN 实时增量实证（快照多次自动更新）；退出连带收口 ✅（安装位路径
  认亲收 dsh+mcp_server）；Ctrl+T/Ctrl+Q 全局占用探测 ✅ 未占用
- **待用户逐项**：①Ctrl+Q 任意前台程序下唤起秒搜迷你框；②搜 C/D/E/F 文件名回车打开、
  Shift/Ctrl+回车定位目录；③`path:`/`ext:`/`size:` 语法与中文命中；④重启 GoodyBox 快照秒加载；
  ⑤设置→快捷键：改任一键即时生效，故意撞占用组合验证拒绝+回滚；⑥「恢复默认键位」还原
  （Ctrl+T 划词 / Ctrl+Q 秒搜）；⑦浏览器里按 Ctrl+T 应弹划词而非新标签（全组合最高优先级）；
  ⑧托盘菜单无「全局文件搜索」项；⑨设置→全盘秒搜：刷新状态/重建索引/打开快照目录；⑩下次
  托盘退出观察 dsh+mcp_server 一并退出（连退语义）；⑪dsh 对话里让 AI 用 goodybox_search_files
  搜全盘文件；⑫**代办卡片展开简介**：回车保存不换行、Shift+Enter 换行、超 4 行块内滚动、
  灰色提示语正确；⑬**三条定时任务**（下个整点/4:00）：应新建会话关联 GoodyBox 默认工作区执行、
  跑完删除该会话（harness 对会话指令的遵从度观察，不遵从反馈给我）；⑭兼容模式卷的改名/新建
  要等快照重建才可见（已知限制非缺陷）
- Phase 1/删球/T-088~T-096 验证项不变
- Phase 1/删球/T-088~T-092 验证项不变

**待开工：Phase 3 dsh bundle 化（动工条件未齐：P1/P2 代码已落地 ✅ + core 真机稳定一周（未满）+ 用户批准（未批））**
- P3-1 PoC 先行（activity_daily 单工具）；计划：[docs/design/20261130-architecture-refactor-plan.md](../design/20261130-architecture-refactor-plan.md) §Phase 3。Phase 2 已随 T-085 落地（dd4f816），用户侧下次 GoodyBox 启动会看到：日报任务 prompt 自动原位升级 v2 + AGENTS.md 托管基线刷新（均无需操作）

**T-095 代办卡片化真机验证（build-check 与 build/Release 双绿 ✅ 2026-12-01 14:21 重链并拉起 PID 7268（含 T-096 设置页口径文案）；仅剩交互验证待用户逐项）**
- 重链已完成：0 错 0 警，ctest 100%（build/Release 92 槽）；新版首启会自动执行托管链（待办 prompt v2 原位升级 + AGENTS.md 基线刷新，无需操作）
- ①卡片形态（圆角卡 + `::` 把手 + 标题行时间/提醒胶囊）与三色描边/文字；②点标题 300ms 平滑展开/收起简介，展开后点简介行内编辑、失焦即存；③把手拖拽换位（别的项让位、松手落位、顺序重启保持）；④卡体横滑删除（过 40% 项宽飞出收高）与点 ×/右键删除同款动画；⑤系统关「在 Windows 中显示动画」→ 全部直达终态；⑥键盘 ↑↓ 选行 / 空格拿起·移动·放下 / Esc 取消 / Delete 删除；⑦MCP `todo_add(title,desc)` 写入卡片展示、格子画标题（≤10 字纪律随托管 prompt v2 自动升级）；⑧旧档无损（title 空回退 text、无简介不展开箭头语义）

**真机验证（旧机：T-088~T-091 全量已重链 ✅ 2026-11-30 22:2x 并拉起：dev 实例运行中、看门狗拉起桌面端 ✅、AGENTS.md 托管基线已刷新含 25 字纪律 ✅；剩余交互验证交用户日常使用）**
- **已实机确认（旧机）**：三件套入表（记录 0 * * * * / 月报 0 4 * * * / 待办 0 * * * * 全 active）+ 保活看门狗拉起桌面端 + 设置页两开关在位
- **待用户逐项**：①桌面端「自动化任务」页看到三条；②双击格子出代办列表——输入行三件套（拖文本进输入框 / 「全天」点成「定时」选时分 / 回车添加）；③代办三色（白等待/勾选绿/往日未完成红/往日已完成绿）；④带时间代办到点弹置顶提醒窗（完成/稍后/关闭）；⑤设置页「默认提前提醒」改 0 不再弹、「待办自动管理」关→桌面端任务消失、再开→回来；⑥下个整点后本日日报被增量更新；月报只含本日之前
- Phase 1/删球验证项不变：**Ctrl+G 唤起桌面端** + 设置页 dsh 页无球开关且「打开」按钮可用 + 四预置幂等 + 日报任务 prompt 自动升级 + AGENTS.md 托管基线刷新

**本机（C 机）Phase 1 真机回归 + T-087 删球验证（build 根已迁 E:\goodybox 全新重建 ✅ 2026-12-01 T-094；代码已拉到 4579af8 而 build/Release 系 40381ad 产物，未重链）**
- 2026-12-01 已拉起核验：进程稳定、dsh patch 自愈指新根 exe、无崩溃产物、悬空自启键已删；**余项待用户真机过**：**Ctrl+G 唤起桌面端** + 设置页 dsh 页无球开关且「打开」按钮可用 + 四预置幂等不受拆分影响 + 日报任务 prompt 自动原位升级 v2 + AGENTS.md 托管基线刷新（80 槽单测已兜底代码层；本机无 ini，翻译 API Key 需设置页重填——11-30 保全 ini 在旧机未随迁）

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

**移交备忘**：①API Key：**本机（C 机）当前无 GoodyBox.ini**——11-30 由 D:\GoodyBox\GoodyBox.ini 原样复制保全的那份 ini 留在旧机，未随 T-088 fresh clone 迁来；翻译功能需在设置页重填 API Key（或从旧机拷 ini，未读内容口径不变）；红线不变（不入仓库、不许读取外传）；②重建前杀 GoodyBox.exe（旧名 GoodyBox.exe 同杀）+ RapidOCR-json.exe；③崩溃自诊日志在 build/Release/crash/（产物名 GoodyBox-*.dmp/.log）；④本机屏幕 150% DPI（物理=逻辑×1.5）；⑤跑 ctest 前 GetAsyncKeyState 自检无 Ctrl/Alt 残留（历史夜间实验曾泄漏修饰键卡下，见 P-046）；⑥桌面日历与 rlqd 复刻版/原版 DesktopCal 不可同时运行（都子类化同两个桌面窗口）；⑦**改名后的数据身份 pin 清单（T-086，勿"顺手统一"）**：QStandardPaths org/app=GoodyBox（数据根 %LOCALAPPDATA%\GoodyBox\GoodyBox）、GoodyBox.ini、tempGoodyBox、MCP 工具前缀 goodybox_*、serverInfo "goodybox"、窗口类名/mutex/共享段/hook DLL（GoodyBoxCalendarHook*）、CMake 中间库目标 goodybox_*、命名空间 goodybox、自启注册表键名 "GoodyBox"、dsh-setup 旧 zip 名——全部是数据/协议/运行时身份，改名换值=数据搬家或断链。安装版已于 2026-11-30 应用户要求卸载（unins000 静默卸 + 悬空自启键删除 + ini/tempGoodyBox 残留清理，D:\GoodyBox 全清）；现仅存开发实例 build/Release/GoodyBox.exe，自启如需在设置页重开（写同名 Run 键 GoodyBox）。**DSH 托管家（T-104）= `%LOCALAPPDATA%\GoodyBox\dsh` 单层**（Paths::dshHome，sidecar 以 DSH_HOME 注入，patch 在其 profiles/web/cordis.patch.yml；程序在 tools/node|dsh）；旧 `~/.dsh` 已随 T-104 授权删除；%LOCALAPPDATA%\GoodyBox\GoodyBox\dsh 是成文/种子数据（digestDir）——**别把托管家与 digestDir 混为一谈，也别按 P-073 时代的 dsh-home 口径去别处找 patch**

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

### P-083 任务编号并行抢占：落码注释全按被占用的编号写
- **关联任务**：T-088 ｜ 记录智能体：Agent_20261130230500
- **现象**：本会话落码期间按下一号 T-087 写注释，结算时发现删悬浮球会话已先入账
  T-087，全部注释与文档引用需整批改名
- **原因**：同日多会话并行开工，编号只存在于主档历史区，开工时无从得知别会话已取号
- **解决**：sed 全仓 11 文件 T-087→T-088 一趟改净。教训：**并行会话开工时先
  `git log --oneline -1` + 读主档历史区顶条确认下一可用号再落笔**；编号出现在注释里
  属正常，但长任务开工前对号是零成本动作

### P-084 任务编号二次抢占：改号后落码中途新号又被并行会话用掉
- **关联任务**：T-093 ｜ 记录智能体：Agent_20261130222645
- **现象**：按 P-083 教训改号 T-091→T-092 后继续落码，交付前 git log 复查发现并行
  会话期间已提交 style T-092（胶囊紧凑化），被迫二次改号 T-093
- **原因**：对号只在开工时做了一次；并行会话持续提交，长任务中途新号失守
- **解决**：全量 T-092→T-093 二次改号（逐文件点名，历史区不动）。教训：**对号
  不是一次性动作——commit/push 前必须重跑 git log --oneline 复核编号**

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

### P-088 Git Bash 内联 cmd //c 调 vcvars+cmake 链静默失败（原记账 P-083，遭远程 P-084 二次抢占终编 P-088）
- 关联任务：T-094 ｜ 记录智能体：Agent_20261201022600
- 现象：`cmd //c "call \"…vcvars64.bat\" && cmake …"` 退出码 1、输出 0 字节，无任何报错。
- 原因：Git Bash 的转义引号传入 cmd 后被拆坏，整条命令未执行。
- 解决：MSVC 链式调用一律写成 `temp_scripts/*.bat`（内含 errorlevel 分级 `exit /b`）再 `cmd //c <bat>` 执行；教训：批内分段退出码便于定位失败环节。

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

> 更早热坑：P-072~P-082 → [handover/archive/pits-072-082.md](handover/archive/pits-072-082.md)

> 更早热坑：P-054~P-061 → [handover/archive/pits-054-061.md](handover/archive/pits-054-061.md)

> 冷坑索引：P-001~P-020、P-024、P-026~P-027 → [handover/archive/pits-001-028.md](handover/archive/pits-001-028.md) ｜ P-008、P-021~P-023、P-025、P-029、P-031~P-035、P-038、P-039、P-046 → [handover/archive/pits-008-046.md](handover/archive/pits-008-046.md) ｜ P-054~P-061 → [handover/archive/pits-054-061.md](handover/archive/pits-054-061.md) ｜ P-062~P-071 → [handover/archive/pits-062-071.md](handover/archive/pits-062-071.md)

## 修改台账

> 维护智能体：Agent_20261117004800

> 更早台账（2026-11-01 ~ 11-20）→ [handover/archive/ledger-arch.md](handover/archive/ledger-arch.md)

| 时间 | 智能体 | 板块 | 操作 | 摘要 |
|---|---|---|---|---|
| 2026-12-03 16:3x | Agent_20261203163000 | 头部 / 历史任务(T-110) / 当前任务(T-110 块) / 台账 / gah(server /inbox 过滤分页+web 筛选分页条+gateway 用例) / git(本笔) / 本机(杀侧车 21184→看门狗补拉 26548) | 用户确认 T-109 交付状态（CRON CRUD+本地库均落地，口径=任务定义在 user-tasks.json）+批「收件箱做分页条件查询」：/inbox 四维过滤+page/pageSize+active 置顶，web 管理系统式筛选条/分页条；scratch 实例浏览器 E2E 全过 | vitest 105 绿；生产侧车新代码运行；距 17:00 整点任务窗口充足 |
| 2026-12-02 18:4x | Agent_20261202122000 | 当前任务(A 级销账) / gah(episodes 分集/spill 兜底/agents-seed 预置/config/chatIdleMinutes/loop spillDir) / git(f0ff89e) / 本机(重启 GAH+AGENTS.md 落盘实证) | A 级修复①②⑤：对话 idle 分集归档（归档不压缩）/单轮超窗 spill 同轮重试/AGENTS.md 预置（六域+双禁令+记忆纪律）；真机 AGENTS.md 落盘实证 | vitest 73 绿；遗留仅 ④session 端点组按需再落；GAH 24340 全修复版运行中 |
| 2026-12-03 11:2x | Agent_20261202122000 | 踩坑记录(P-108) / gah(prompt currentTimeLine+loop systemPromptOverride+main per-run 装配) / tests(prompt 时刻注入) / git(745b5a2+本笔) / 本机(重启 GAH 12536) | 用户报「监控开了但 MCP 查无内容」：agent 幻觉日期查 2026-02-14（非今天）——提示词缺权威时钟，每轮装配 currentTimeLine 修复；另答疑 MCP 边界（跨围栏读写必须走域工具=审计/打码/协议一致，不做裸 fs） | vitest 88 绿；监控数据正常记录（今日 textlog 74K）；12:00 起观察日报产出 |
| 2026-12-03 10:3x | Agent_20261202122000 | 踩坑记录(P-107) / 当前任务(观察期事件二) / gah(sanitize 净化器+loop 装配净化+compaction 边界修复) / tests(sanitize.test 四组+边界回归) / git(eb04cd3+本笔) / 本机(重启 GAH+治愈验证) | 定时归纳 wake 400 根因修复：压缩基线带毒（悬空 tool）三层修复（净化器/装配净化/边界回退+基线净化双保险），治愈验证用生产中毒会话真实副本真机跑通 | vitest 87 绿；GAH 21000 带修复运行；每小时任务恢复 |
| 2026-12-03 15:0x | Agent_20261202122000 | 头部 / 双历史头去重 / 历史任务(T-109 结算) / 当前任务(T-109 三批块) / 台账 / requirements(需求单落盘) / git(批1-3+docs 多笔) / 本机(重链重启+CRON E2E) | T-109 三批收官：①收件箱增删查（多选批量删 tombstone+每条目工作流时间线，动态页删除）②node:sqlite 本地库+结构化过滤/SELECT 白名单查询 ③自动化任务第四视图（内置间隔可调文件协议+用户自定义 CRON 五段零依赖解析器）；CRON E2E 真机 PASS | vitest 104 绿；domain_tests 绿（间隔/月报时刻用例）；需求单 requirements/20261203-inbox-cron-db.md |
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
| 2026-12-02 04:0x | Agent_20261202002700 | 头部 / 历史任务(T-106/T-105 并入) / 当前任务(真机块并入) / 踩坑记录(P-101/P-102 并入，第二轮让号) / 台账 / 归档(删本地 pits-072-091.md) / git(合并 origin/master 65f6d88+e9796f4) | 撞号结算（两轮）：远端已用 T-104/P-097~P-099，本地让号（运行#2→T-105、运行#3→T-106、坑→P-101/P-102，原号留在提交信息）；DshModule 清隐+网页版与本地优化双方意图全保留；远端贴歪的台账行归位 | 合并后全量构建+ctest 复验 116 绿 |
| 2026-12-02 05:5x | Agent_20261202014500 | 历史(T-104 追加) / 当前任务(清隐接力挂起) / 踩坑记录(P-099) / 台账 / src(DshModule prunePreviousRunSessions+网关协议) / git(01be68e 提交推送) / 本机(积压 18 会话 gateway 归档 18/18 + relay_t104b 布防) | T-104 追加：会话清隐（产品侧每拍归档上一轮投递会话，网关协议实测破译） | build-check 0 警 ctest 全绿 |
| 2026-12-02 03:4x | Agent_20261202002700 | 头部 / 历史任务(T-106) / 当前任务(T-105/T-106 真机块并档) / 踩坑记录(P-102 入坑+P-078/079 归档 pits-072-091+索引更新) / 台账 / core(ChineseCalendar/IconService/SnapshotOcrPipeline) / ocr+translation(三件抽纯) / ui(九文件三件等价重构+R3-1 四件) / tests(+4 用例 116) / git(本笔提交) | T-106 /optimize 运行 #3 四批结算（R3-1 回归+小修/R3-2 core/R3-3 测试补强/R3-4 UI 重构），修改→验收全闭环零回滚 | ctest 116 全绿（112+4）；降级复审：可动手 4 做完、维持 3、关闭 1；观感/交互类待真机 |
| 2026-12-02 03:01 | Agent_20261202002700 | 快照(当前状态 build 句) / 台账 / 本机(build/Release 重链 T-105 产物 + PowerShell 拉起) | T-105 重链拉起：用户托盘退出条件满足，生产树 ctest 112 全绿，GoodyBox PID 30056 + mcp_server PID 33988 上线 | 观感类改动生效；PowerShell Start-Process 拉 GUI（P-090 口径） |
| 2026-12-02 02:5x | Agent_20261202002700 | 头部 / 快照(当前状态 build 句) / 历史任务(T-105) / 当前任务(T-105 真机块+回归块 build 句) / 踩坑记录(P-101) / 台账 / 全仓代码(36 文件：search 引擎/DshProvision/Settings/CalendarSettings/SmartRectDetector/mcpserver 四件/UI 七件/CMake 两件) / tests(+19 用例) / docs(README 19 处+handover 压实 484→316+design 状态注+ledger 运行 #2) / git(本笔提交) | T-105 /optimize 运行 #2 八批结算（测试保护网/搜索引擎/小修集合/DshProvision/MCP/UI 6A/UI 6B/文档），修改→验收全闭环零回滚 | ctest 112 全绿（基线 93+19）；构建 0 错 0 新警告；观感类待真机 |
|---|---|---|---|---|
| 2026-12-02 02:5x | Agent_20261202014500 | 头部 / 快照(dsh 流程 web 形态+scripts/tools 口径) / 历史任务(T-104) / 当前任务(T-104 真机验证块) / 踩坑记录(P-097/P-098 + P-072~P-082 归档 pits-072-082.md 原文剪切) / 台账 / requirements(20261202-dsh-web) / src 六文件(DshModule/DshProvision/Paths/SettingsDialog/domain_tests) / git(d640460 提交推送) / 本机(终版接力：删 ~/.dsh+build/Release 重链+新版拉起) | T-104 DSH 网页版形态：桌面端退役改 sidecar+浏览器，托管家单层纳管，双层根因排障+会话身份戳修复 130 处 | build-check 0 警 ctest 全绿；网页版全图激活投递冲出；主档 381→~430 行 |
|---|---|---|---|---|
| 2026-12-01 23:4x | Agent_20261201201000 / 历史(T-103 再追加终案) / ui(CalendarRenderer 玻璃分支摘除+CalendarPanel 壁纸机器全拆+SettingsDialog 毛玻璃卡删除) / 本机(重链拉起) / git(本笔提交推送) | T-103 终案：删毛玻璃特效只留透明度（纯透明直透桌面；glassEffect 字段留 MCP 兼容不消费；provider 类留收纳盒） | ctest 全绿 |
| 2026-12-01 23:10 | Agent_20261201201000 / ui(DesktopWallpaperProvider 强模糊降饱和提亮) / core(CalendarTheme 曜石→松烟+obsidian 别名) / tests(别名断言) / 本机(23:10 重链拉起) / git(本笔提交推送) | T-103 追加：毛玻璃对齐 Fluent acrylic 配方（强模糊+降饱和提亮，脏斑→色雾）+ 曜石重铸松烟（Everforest） | ctest 全绿；新旧配方对照图验证 |
| 2026-12-01 22:45 | Agent_20261201201000 | 头部 / 历史任务(T-103) / 台账 / core(CalendarSettings 新键+CalendarTheme 新模块+CMake) / ui(CalendarRenderer token 化+SettingsDialog 外观组) / tests(+calendar_settings_appearance) / 本机(22:41 重链拉起) / git(本笔提交推送) | T-103 桌面日历外观设置：四套配色方案（墨玉/曜石/云白/暖沙）+ 底板透明度滑杆（只降底板文字不透明），即时生效；旧档缺键观感不变 | ctest 94 全绿；用户数据与默认观感无损 |
| 2026-12-01 22:10 | Agent_20261201201000 | 头部 / 历史任务(T-102) / 踩坑记录(P-096) / 台账 / resources(app_icon.svg 新 logo) / packaging(GoodyBox.ico 7 帧重出) / scripts(make_ico.py resvg 回退) / 本机(22:10 重链拉起) / git(本笔提交推送) | T-102 新 Logo「开盒惊喜」+ 图标管线 resvg 回退（Edge headless 本机静默失效） | ctest 全绿；7 帧 ico 校验过；B 方案 SVG 留档可切换 |
| 2026-12-01 21:05 | Agent_20261201201000 | 头部 / 历史任务(T-101) / 踩坑记录(P-094/P-095) / 台账 / docs(全库洗名 45 文件 348 处+病句修复) / 全仓代码(命名空间/CMake 目标/工具前缀/窗口类/SHM/hook DLL 名/prompt/任务 id/基线/路径/ini/自启/单测名/QR 夹具) / 本机(数据根 656MB 改名+调度+工作区+patch+会话目录人工迁移+桌面端重启) / git(本笔提交推送) | T-101 全库洗名 + 数据身份统一：零旧名口径（含注释与交接文档），迁移代码不保留（本机一次性人工落地） | ctest 92 全绿；用户数据无损验证；全库文本 grep 零命中 |
| 2026-12-01 20:10 | Agent_20261201201000 | 头部 / 历史任务(T-100) / 当前任务(验证块补 T-100) / 台账 / ui(CalendarTodoPanel 输入区两行+✏ 编辑+浮层编辑器摘除+面板 520 / SettingsDialog 导航滚动条根修) / dsh(DshProvision target 升级清 involvedSessionIds) / 本机(20:05 双目标重链拉起+三旧会话清理) / git(本笔提交推送) | T-100：代办编辑下沉输入区（卡片只读 + ✏ 回填，回车原位替换保序保勾选）+ 输入区两行（标题 ≤10 字/简介 4 行/回车确认 Shift+Enter 换行）+ 设置页导航滚动条根修（nav 吃满纵向+滚动条常关）+ 三钉死旧会话文件层清理 | ctest 全绿；活档 involved 全空验证 |
| 2026-12-01 19:45 | Agent_20261201194000 | 头部 / 历史任务(T-099) / 踩坑记录(P-093) / 当前任务(验证块并入 T-099) / 台账 / dsh(DshProvision target=new+managedTaskTarget/managedTargetCwd+三 upgrade target 托管升级+日报 v6/月报 v3/待办 v4+待办补 v0 真种子+DshProvision.h 注释) / tests(domain_tests 注入/升级/待办三处 target 断言) / 本机(19:41 双目标重链拉起) | T-099 托管任务投递目标修正：new_once→new（每次投递新建会话+create.cwd 默认工作区）+ prompt 新版撤 step-0 + P-093 断链修复（待办真种子补录）；DeepSeek-flash 查证已在 patch 钉死无需改 | ctest 全绿；schedule.json 三任务 19:40 验证已同步 new |
| 2026-12-01 17:20 | Agent_20261130222645 | 头部 / 历史任务(T-098 追加) / 台账 / ui(SettingsDialog 尺寸随主屏自适应) / 本机(17:14 重链拉起) | 设置窗口尺寸随主屏自适应（用户反馈 150% DPI 长页面滚动条频发）：920×660 固定 → 按可用区域放宽至 ~1120×880，小屏维持设计尺寸；17:14 重链拉起 | ctest 全绿；桌面日历页一屏可见 |
| 2026-12-01 16:55 | Agent_20261130222645 | 头部 / 历史任务(T-098) / 当前任务(验证块并档 T-098) / 踩坑记录(P-092) / 台账 / ui(CalendarTodoPanel DescEditor 回车保存+Shift 换行+固定 4 行+提示语) / dsh(DshProvision 日报 v5/待办 v3/月报 v2+monthlyProbePromptVersions+upgradeManagedMonthlyProbe+sync 调用+DshProvision.h 声明) / 本机(重链 16:49 + 拉起) | T-098 收尾：简介编辑改版（固定 4 行滚动块/回车保存/Shift+Enter 换行/提示语）+ 三托管任务会话语义版本化升级（新建会话关联默认工作区/跑完删会话；月报补 upgradeManagedMonthlyProbe）+ 更新能力盘点入档；更新能力盘点结论：本体 ✅/DSH 首装 ✅ 已装交官方自更新 | ctest 93 全绿；GoodyBox.exe 16:49 重链拉起（mcp_server 源码未动无需重链）；P-092 入坑（接力漏挂口头先行） |
| 2026-12-01 15:50 | Agent_20261130222645 | 头部 / 历史任务(T-097) / 当前任务(T-093+T-097 验证块合并) / 台账 / settings(Settings 五键+GlobalHotKey rebindKey+AppServices 名册重绑)/ui(HotkeyButton+SettingsDialog 快捷键页+全盘秒搜组)/五模块(Settings 化+名册)/core/search(SearchEngine requestRebuildAll)/本机(双目标重链 15:43+拉起) | T-097 收尾：设置页「快捷键」页（五键录入式改键+冲突回滚+恢复默认）+全组合键最高优先级钩子+划词 Ctrl+T/秒搜 Ctrl+Q 改版+秒搜托盘撤项+设置组（状态/重建/目录）；双目标重链 15:43 上线拉起 | ctest 93 全绿（92+1）；拉取合并远程 T-094~096（旧机产出）；git 提交推送见同批 docs 提交 |
| 2026-12-01 14:35 | Agent_20261201111830 | 头部 / 历史任务(T-096) / 台账 / core(Settings.h 注释收口) / ui(SettingsDialog 组名+Key 卡文案) / 本机(重链 14:21 + 拉起 PID 7268) / git(分两笔提交推送 master) | T-096 大模型 API 全局唯一口径（用户裁定）；build/Release 重链（含 T-095 卡片化）并拉起；T-095+合并结算+T-096 三批入 git 推 cyling250/goodybox | 翻译默认即 DeepSeek，用户待设置页贴 Key；真机验证八项清单待用户 |
| 2026-12-01 13:10 | Agent_20261201111830 | 头部 / 历史任务(T-095) / 当前任务(T-095 验证块) / 踩坑记录(P-091) / 台账 / core(CalendarTaskItem title/desc) / ui(TodoPanel 卡片化+三效果+键盘读屏 / Renderer displayTitle) / mcpserver(todo_add/edit/list 增参) / dsh(DshProvision 基线+todoPromptVersions+upgradeManagedTodoTask) / tests(+3 槽、25 字断言改版) / README / requirements(需求单) / build-check 全新构建 | T-095 代办卡片化 + 三效果（donglang.linter.top 三份效果文档参数照搬；提问轮用户跳过按推荐代决三项）；本机撞号合并结算（T-094/P-088~090 重编）同批入账 | build-check 0 编译警告 ctest 92 槽全绿（89+3）；本机 build/Release 未重链（运行中旧版）待用户退出；代码未提交 |
| 2026-12-01 12:05 | Agent_20261130222645 | 头部 / 历史任务(T-093 入账) / 当前任务(在途三→真机验证块) / 踩坑记录(P-084) / 台账 / build/Release 双目标重链 + 本机拉起 + 推送 | T-093 收尾：终版接力收 dsh+mcp_server → 双目标重链上线（连退语义+MCP 搜索工具）→ 拉起，保活看门狗拉回桌面端，五卷快照全载；推送 40381ad..4579af8 | ctest 89 全绿；剩余交互验证交用户日常使用 |
| 2026-12-01 12:05 | Agent_20261201111830 | 头部 / 快照(当前状态 build 句) / 历史任务(T-094 重编入列) / 当前任务(真机验证双块并档) / 踩坑记录(本机 P-083~085 重编 P-088~090) / 台账 | 拉取 origin/master（40381ad→4579af8，远程 T-088~T-093 日历代办+AI 自动化+排版修+全盘秒搜）与本机未提交结算合并；撞号结算：本机 T-088(E 盘重建)→T-094、本机坑→P-088~090（远程 P-083/P-084 两度抢占，二次让号） | 本机 build/Release 系 40381ad 产物不含代办/秒搜，待重链；handover 合并结果暂存未提交 |
| 2026-12-01 11:55 | Agent_20261130222645 | 当前任务(在途三更新) / 台账 / dsh(DshProvision+ourDesktopRunning/shutdownOurDesktop、DshModule 保活严判+shutdown 连退) / DshModule.h 注释 / temp_scripts(relay_t093_final.sh) | T-093 批注落地：五卷索引真机全就绪（11:42~11:49 快照齐，PowerShell 拉起零弹窗）；保活看门狗改认安装位实例；GoodyBox 退出连带收口安装位桌面端+mcp-server（路径认亲防误杀自装副本）；连退语义在 build-check，终版接力挂起等用户退出 | ctest 全绿；术语正名：重链接力≠保活看门狗 |
| 2026-12-01 11:18 | Agent_20261201111830 | 头部 / 当前任务(回归块) / 踩坑记录(P-090) / 台账 / 移交备忘① / 本机(拉起 GoodyBox.exe + 删悬空自启键 GoodyBox) | T-088 后启动核验：进程稳定、patch 自愈指新根 exe、无崩溃产物；悬空 Run 键（指 E:\goodybox 旧根）删除；备忘①/回归块纠正 API Key 口径（本机无 ini 需重填） | 真机验证余项（Ctrl+G/四预置/日报升级）仍待用户 |
| 2026-12-01 02:26 | Agent_20261201022600 | 头部 / 快照(当前状态 build 句/Python 环境行) / 历史任务(T-094) / 当前任务(回归块) / 踩坑记录(P-088/P-089) / 台账 / host(删 E:\goodybox、新建 E:\goodybox 克隆+tools+build) / requirements(需求单) | T-094 E 盘全新重建：删旧根→fresh clone→install_qt/install_rapidocr→VS2026 Release 重建 | 0 编译警告，exe/MCP server/钩子 DLL/Qt 运行库全部署；ctest 未跑；真机验证待用户 |
| 2026-11-30 23:55 | Agent_20261130222645 | 头部 / 当前任务(在途三追加兼容模式) / 台账 / core/search(UsnJournal+enumerateByWalk、SearchEngine+degraded 三方法) / 细档 t092(兼容模式+三轮探针) / temp_scripts(探针×3+walk_probe+看门 v2) | T-093 真机排障：C/D/E/F 卷句柄非管理员被拒（疑 BitLocker/策略）→ 目录游走兼容模式（C 盘 62.7 万条 28.8s 实测）；首轮重链已完成（G 盘 $MFT 直读 20s/357MB 快照实证） | ctest 89 全绿；看门 v2 挂起待用户二次退出重链兼容模式补丁 |
| 2026-11-30 22:55 | Agent_20261130222645 | 头部 / 快照(描述/模块清单/modules/core/ui/mcpserver/测试数) / 当前任务(在途三 T-093) / 台账 / core(search 五件新建)/ui(search 新建)/app(SearchModule+组合根+三 CMake)/mcpserver(+1 工具)/paths(+出口)/tests(+4 槽)/requirements 需求单/细档 t092 | T-093 全盘文件秒搜落码：$MFT 直读+USN 增量+快照持久化+Alt+Q 迷你框+MCP search_files；开源 fastfind/WinShun(MIT) 移植；build-check 全链路链接过 | ctest 89 全绿；build/Release 重链看门已挂待用户托盘退出；P-083 复刻改号 T-091→T-093 |
| 2026-11-30 22:25 | Agent_20261130230500 | 头部 / 当前任务(验证块收敛) / 台账 / build/Release 重链 + 本机拉起 GoodyBox+桌面端 + ~/.dsh/AGENTS.md 实机确认 | T-091 收尾：全量重链上线（T-088~T-091），看门狗拉起桌面端 ✅、托管基线 25 字纪律刷新生效 ✅ | ctest 85 全绿；剩余交互验证交用户日常使用 |
| 2026-11-30 22:20 | Agent_20261130230500 | 头部 / 历史任务(T-090) / 当前任务(真机验证块收敛) / 台账 / ui(TodoPanel 输入行三件套) / README(速记撤除) / build/Release 重链 + 本机拉起 GoodyBox+桌面端 / ~/.dsh schedule.json 实机确认 | T-090 结算：输入行拆分（可拖入文本框+全天/定时+时分选择器，速记撤除）；全量重链上线（T-088/T-089/保活/输入行） | schedule 三件套实机 active ✅；看门狗拉起桌面端 ✅；ctest 85 全绿；剩余交互验证待用户 |
| 2026-11-30 22:05 | Agent_20261130230500 | 头部 / 历史任务(T-089 追加保活) / 台账 / Settings(+keepAlive) / DshModule(60s 看门狗+启动拉起+槽) / DshProvision(dshDesktopRunning 公开化) / AppServices(+槽) / 设置页(+保活开关卡) / README(两处) | T-089 批注追加：桌面端保活（随启动拉起+看门狗，用户拍板）——回应"DSH 没启动如何保证工作"；保活是三件套任务可靠执行的前提 | build-check 0 警告 ctest 85 全绿；build/Release 未重链 |
| 2026-11-30 23:58 | Agent_20261130230500 | 头部 / 快照(dsh 流程/测试数) / 历史任务(T-089) / 当前任务(四段真机回归块) / 台账 / core(TodoScheduler+Settings) / ui(色表+格子面板三色+设置页开关) / dsh(Provision 三件套+Module/AppServices 槽) / tests(+2 槽) / README(三处) / requirements 需求单 | T-089 AI 自动化记录与待办管理结算：三件套调度（记录 v4 全天每小时/月报探查 4:00 只记本日之前/待办自动管理每小时·开关默认开）+ 代办三色；build-check 0 警告 ctest 85 全绿 | build/Release 未重链（PID 31284 运行中）；schedule 三件套待下次 GoodyBox 启动写入 |
| 2026-11-30 23:22 | Agent_20261130230500 | 头部 / 快照(当前状态) / 当前任务(真机回归块) / 台账 / build/Release 增量重建 + 本机拉起 dev 实例 | T-088 收尾：用户托盘退出 GoodyBox+dsh 后重链 build/Release（GoodyBox.exe/mcp_server/hook DLL 全带 T-088；首跑遇 C1041 PDB 竞态重跑即过）；GoodyBox.exe PID 31284 运行中 | ctest 83 全绿；待用户真机验证（清单在当前任务块） |
| 2026-11-30 23:12 | Agent_20261130230500 | 头部 / 快照(描述/dsh 流程/core/ui/mcpserver/测试数/当前状态) / 历史任务(T-088) / 当前任务(真机回归块+验证项) / 踩坑记录(P-083) / 台账 / core(TodoScheduler 新建+TaskStore/Settings 兼容字段) / ui(EventEditor 删→TodoPanel+Alert 弹窗新建+Panel 三槽+SettingsDialog 提醒卡) / app(CalendarModule 控制器) / mcpserver(todo 五件+settings 透传) / tests(+3 槽) / README(四处) / requirements 需求单 | T-088 桌面日历代办系统结算：双击改代办列表+提前量置顶提醒窗+MCP 五工具；build-check 旁路验证（P-081 纪律，不碰运行中 build/Release） | 0 编译警告 ctest 83 用例全绿；MCP 冒烟 8 步全过；build/Release 未重链待用户重启 |
| 2026-11-30 21:05 | Agent_20261130202200 | 头部 / 快照(描述/dsh 流程/ui 库/测试数/构建命令) / 历史任务(T-087) / 当前任务(回归块) / 台账 / src 全域删码（球三件+DesktopStack+心跳链+设置卡）/ tests（五用例删）/ README 六处 / DshSetupWizard 文案 | T-087 删悬浮球+热键收简 Ctrl+G（用户批注裁定；AskUserQuestion 两答：Ctrl+G/心跳放弃）；mcp goody_vk 字段保留值改常量 | 编译 0 警告 ctest 绿 80 用例；GoodyBox.exe 重链待进程退出 |
| 2026-11-30 20:42 | Agent_20261130202200 | 移交备忘①⑦ / 头部 / 台账 / 本机（静默卸载 D:\GoodyBox + 删悬空自启键 + 拉起 dev 实例） | 用户批注裁定：卸载安装版、拉起项目——ini 原样复制保全 API Key（未读内容）；D:\GoodyBox 全清；GoodyBox.exe 运行验证 + dsh patch 自动指新根目录 exe | 快照/移交备忘同步安装版退场与 dshHome=~/.dsh 口径 |
| 2026-11-30 20:30 | Agent_20261130202200 | 头部 / 快照(29行exe名/44 dist/64 当前状态/移交备忘①⑦) / 当前任务(Phase 1 回归块) / 台账 / README+src 注释(8 处 exe 名漏网) / 远程接线与推送 / build/ 全新重建 | T-086 收尾：origin→cyling250/goodybox 推 master+8 tags；旧仓已删（v0.6.0 Release 随之消失）；build/ 随根目录改名消失后全新重建，首次含 Phase 1/2 | 0 编译警告 ctest 绿；开发实例 ini 待重填 API Key；重出包待用户决策 |
| 2026-11-30 18:40 | Agent_20261130172614 | 头部 / 快照(项目名称/packaging/build/命令/移交备忘⑦) / 历史任务(T-086) / 台账 / 全仓品牌 sweep（CMake/src/iss/scripts/tests/README，31 文件） / packaging 两文件 git mv / git remote 移除 | T-086 品牌改名 GoodyBox→GoodyBox：exe/iss/文案全套 + 数据身份 pin + 托管标记兼容 + prompt v3，提交 60b8e40 | 0 警告 ctest 85 槽全绿；实机 dsh 已装自启、patch 自动刷新 |
| 2026-11-30 18:05 | Agent_20261130172614 | 头部 / 踩坑记录(P-082) / 台账 / DshDesktopSetupService(三修 a9d6ee6) / 本机(卸载 dsh+重建 build/Release+重启 GoodyBox) | 向导下载收尾误报三修；.part SHA-512 实证无损；dsh 卸载重装流程交用户向导走 | build 0 警告 ctest 85 槽全绿；AGENTS.md/schedule v2 已实机生效 |
| 2026-11-30 17:50 | Agent_20261130172614 | 头部 / 快照(当前状态/测试数) / 历史任务(T-085) / 当前任务 / 台账 / DshProvision+domain_tests(Phase 2) | T-085 结算：Phase 2 月报滚动更新提交 dd4f816（prompt v2/版本化升级/基线同步） | build-check 0 警告 ctest 85 槽全绿 |
| 2026-11-30 17:30 | Agent_20261130172614 | 头部 / 项目快照 / 历史任务(T-083/T-084) / 当前任务 / 踩坑记录(P-081) / 台账 / README / docs(design 计划七条修订) / requirements / .gitignore / src+tests(P1-1/P1-2/P1-3) | 计划评审（三路取证、七条意见、用户采纳）；T-083 免验收提交 ff6f490；Phase 1 全落地 31ff32c/8700898 + P1-4 文档同步 | build-check 旁路 0 警告 ctest 84 槽全绿；build/Release 待 dsh 关闭后重建 |
| 2026-11-30 14:06 | Agent_20261128115200 | 头部 / 项目快照 / 历史任务(T-082) / 当前任务 / 台账 / 归档 ledger-arch(11-20 两行) / docs(optimization ledger) | T-082 结算：/optimize 10 批提交 f5c47de；在途块移出，遗留项（真机验证、待用户决策 10 项、后置批）留当前任务 | 合并后重建 0 错误 0 编译警告，ctest 79 槽全绿 |
| 2026-11-30 | Agent_20261128115200 | 全文（合并 v0.6.0 后重做压实）/ 头部 / 项目快照 / 当前任务 / 踩坑记录 / 台账 / 归档×4（header-updates-002、tasks-078、pits-062-071 新建，ledger-arch 追加）/ 细档 t078 / src+tests+README（/optimize 批 1-9，未提交） | 拉取 4d36426（T-079 + v0.6.0）并与本地 /optimize 改动合并：代码零重叠；handover.md 与 ledger-arch.md 以远端为基底重做归档压实（T-074 进度块 / T-078 条目 / P-062~P-071 / 头部栈 / ≤11-19 台账行原文剪切，ledger-arch 取并集）；快照按 v0.6.0 与 T-078 后现状刷新 | /optimize 批 1-9 代码改动仍未提交（src/tests/README 等 41 文件）；合并后重建 0 错误 0 编译警告，ctest 79 槽全绿 |
| 2026-11-29 20:42 | Agent_20261129201800 | 头部 / 历史任务(T-080 相关坑) / 踩坑记录 / 台账 / 头部栈压实归档 | 「桌面闪退」取证：explorer 20:28:51 c0000409（强杀宿主后孤儿钩子 DLL 触发）；关联同日 19:23:10 dll_unloaded c0000005；P-080 入账，根修列 T-081 候修 | 当前 explorer(20160)+GoodyBox(25620) 新构建双稳定，新 DLL 已注入 |
| 2026-11-29 20:35 | Agent_20261129201800 | 头部 / 快照 / 历史任务 / 踩坑记录 / 台账 / packaging(iss) / requirements / temp_scripts(release 脚本) | T-080：v0.6.0 发版（推送 T-079+bump+iss 摘 dsh 死链下载+Excludes 收口）；Release 462333183+资产 55.3MB；P-078/P-079 入账 | 构建 ctest 绿；releases/latest 验证 0.6.0；本机 GoodyBox 已重启 |
| 2026-11-29 19:25 | Agent_20261129190500 | 头部 / 历史任务 / 踩坑记录 / 台账 / 细档 t079 / host(DesktopSurfaceHost) + hook(calendar_hook) + panel(CalendarPanel) / temp_scripts 取证脚本 | T-079：换显示器日历消失根修 4 处（看门狗 StopDock 舞步/槽矩形钳画布/DLL 源矩形钳位图/dpr 换算收敛）+P-076/P-077 入账 | 构建 ctest 全绿；重启复验段 2560×1600 槽矩形正确；运行中换屏回归待用户下次换屏 |
| 2026-11-23 01:15 | Agent_20261122011419 | 头部 / 历史任务 / 台账 / src 全域（模块改名+退役+重写）/ tests / CMake×3 | T-078 M1：后台化改造+goody→dsh 全局改名（40 文件）；三链迁移实测 PASS | 构建 0 编译警告 ctest 全绿；0185bcf；M2 安装器编排待做 |
| 2026-11-22 23:40 | Agent_20261122011419 | 头部 / 历史任务 / 台账 / core update(+Downloader) / ui dsh(+UpdateService) / app(Main+Goody) / DshWindow.h | T-077 自动更新：Release 自装+dsh npm 编排+24h 定期+弹窗确认 | 数据面自证 npm/GitHub 通；6493e6f |
| 2026-11-22 23:00 | Agent_20261122011419 | 头部 / 台账 / ui dsh 两文件 | T-076b：dsh sidecar 看门狗（自动重启指数退避+dsh-runtime.log） | 端到端实证杀进程 10s 内复活；f3be7ea |
| 2026-11-22 04:05 | Agent_20261122011419 | 头部 / 历史任务 / 归档 tasks-066-073 / 台账 / ui goody（GoodyBallFx 新建+Ball 重写）/ CMake(ui) | T-076 动效全量批：GoodyBallFx 系统新建 18 项动效+窗体 88+主时钟 30fps；存量压实（T-066~T-073 剪切归档） | 构建 0 编译警告 ctest 全绿；待目测 |
| 2026-11-22 02:55 | Agent_20261122011419 | 头部 / 历史任务 / 台账 / renderer | T-075 目测收口：首帧负坐标修 bdadf4d + 「有记录」日期标识 2b6b582 | 构建 0 编译警告 ctest 全绿；用户目测通过 |
| 2026-11-22 02:20 | Agent_20261122011419 | 头部 / 历史任务 / 台账 / ui calendar 五文件 / core CalendarLayout 两文件 | T-075：摘要入口改道日程编辑器（格内链接撤除+编辑器标题行直弹 notepad） | 构建 0 编译警告 ctest 全绿；3315cfe；未目测 |
| 2026-11-22 01:15 | Agent_20261122011419 | 头部 / 当前任务 / 踩坑记录 / 台账 / docs(验收手册) / mcpserver 两文件 | T-074 收口冲刺：提交态复验+MCP 25 件冒烟 13/13+截图历史 6/6+安装器走查；双缺陷修复（ocr_image 注册+box UAF）a6e2a59；P-074/P-075 入账；验收手册落 docs | 构建 0 编译警告 ctest 全绿；7 项真机验收待用户 |
| 2026-11-22 01:55 | Agent_20261121184000 | 头部 / 当前任务 / 台账 / packaging(iss) / scripts(pack) / pin / app(Box+CaptureHistory+Main) / mcpserver / CMake | T-074 M3：安装器联网装 dsh+截图历史层+收纳盒实时重载；ISCC 编译验证 | 构建 0 编译警告 ctest 54 绿；03ab228；全链路复验（mcp 子进程存活） |
| 2026-11-22 01:05 | Agent_20261121184000 | 头部 / 当前任务 / 台账 / mcpserver / app(Main+Watcher) / goody / settings / main / dsh-home AGENTS.md | T-074 M2.5：域工具 16 件（22 清单）+dirty 跨进程协议+心跳呼吸+单实例+日志撤离 | 构建 0 编译警告 ctest 54 绿；595aa07；打包决策点待用户 |
| 2026-11-22 00:15 | Agent_20261121184000 | 头部 / 当前任务 / 踩坑记录 / 台账 / src(mcpserver) / CMake / tests / dsh-home 配置 | T-074 M2：MCP 服务器六工具+协议框架+dsh patch 注入+AGENTS.md 工作流+2 用例 | 构建 0 编译警告 ctest 54 绿；端到端实证（mcp 子进程存活）；P-073 入账 |
| 2026-11-21 22:45 | Agent_20261121184000 | 头部 / 当前任务 / 台账 / assistant+goody+settings+app 源码 / CMake / tests / dsh-home AGENTS.md | T-074 删除批：旧 Goody 域全量退役+domain_tests 手术+记忆迁移（空）+AGENTS.md 人格基线 | 构建 0 编译警告 ctest 52 用例全绿；bc9abb9+8270ab3 提交 |
| 2026-11-21 21:40 | Agent_20261121184000 | 头部 / 当前任务 / 台账 / settings 源码 / app 模块 / ui 源码 / CMake / 归档 | T-074 M1 融合批：DshWindow 常驻窗+GoodyModule 切路由+设置页收窄+WebView2Loader 部署；存量验收块 T-067~T-072 剪切归档；用户三拍板入账 | 构建 0 编译警告 ctest 99 绿；node 常驻实证待目测 |
| 2026-11-21 21:10 | Agent_20261121184000 | 头部 / 当前任务 / 台账 / scripts / tools / src(ui/dsh+dsh_poc) / CMake | T-074 M1：安装脚本两件+Node/dsh 落 tools+WebView2Host/DshRuntime/dsh_poc 落码+CMake gated 块；侧车冒烟出启动 URL 成功 | dsh_poc.exe 构建 0 编译警告已拉起待目测；interface 宏坑当场修 |
| 2026-11-21 20:05 | Agent_20261121184000 | 头部 / 历史任务 / 当前任务 / 台账 / 需求单 / 设计文档 | T-074 M0：dsh 全量盘点（子代理重下载）+sidecar 定案+三文档落盘；T-073 入历史（UI 否决，行为修复保留） | npm/Node/WebView2 渠道全验证；M1 待开工 |
| 2026-11-21 18:50 | Agent_20261121184000 | 头部 / 当前任务 / 台账 / ui(settings+goody) 源码 | T-073：界面美化精修（设置导航指示条/标题层次/留白 + Goody IME Enter 守卫/空态欢迎卡/行高 150%/消息间距/composer 焦点描边/细滚动条/过程行光环） | 构建 0 编译警告 ctest 99 绿；未提交待目测 |
| 2026-11-21 01:35 | Agent_20261120005535 | 当前任务 / calendar 源码 / 台账 | T-072：日程编辑器撤工具条/页脚+窗高收缩+弹出位置格心居中（f4f0f4f，用户两截图批注） | 构建 0 警告 ctest 99 绿；新版已拉起待目测 |

| 2026-12-03 01:1x | Agent_20261203004000 | 当前任务(可观测性批次) / gah(obs 新模块/gateway /inbox·/obs·replay/web 四视图/outbox 失败件/main 接线) / src(ui SettingsDialog apiGroup 移驻智能体页) / 未提交 | GAH 可观测性：收件箱视图+统计落盘回放+明细展开+三件套失败托盘气泡；「大模型 API」移驻智能体页 | vitest 82 绿；test key 冒烟端到端实证（/obs 计数/落盘/replay=0 全中）；未 commit |
| 2026-12-03 01:2x | Agent_20261203004000 | 本机(GoodyBox.ini translate/apiKey 空键修复→test key 写入+重启) / 运行位(侧车 PID 36512) | 三件套 01:00 双 401 根因=ini apiKey 空（失败提醒链实战首秀：outbox 双失败件 01:00:32 已气泡送达）；key+deepseek-v4-flash 直测 200 通 | 下拍三件套 02:00 望转绿；用户 test key 仅存本机 ini（不入库不入包） |
| 2026-12-03 01:2x | Agent_20261203004000 | gah 随包分发(5fd7bed) / src(GahModule gahNodeExe 三级) / temp_scripts(pack_gah_runtime) / packaging(包 71→94MB) / P-106 新坑 | GAH 随包：随包 node 优先 + gah 源/生产依赖铺进 Release；安装包重出并核验入包 | 真机侧车走 gah-node/node.exe；ISCC 全中；未发 GitHub Release |
| 2026-12-03 01:2x | Agent_20261203004000 | release(v0.6.1) / CMakeLists+iss 升版 / temp_scripts(gh_release) / Release 上线 | v0.6.0 标签在旧提交不改写，升 0.6.1 发正式 Release：tag v0.6.1 + 安装包 93.4MB 上传，update 链恢复 | API 核验 draft=false/asset uploaded；0.5.1 用户将收到更新提示 |
