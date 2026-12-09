# 项目交接文档

> 本文档由 AI 维护，用于任务交接。主档 ≤ 500 行，旧条目见 docs/handover/archive/（按编号按需检索，不通读）。
> 最后更新：2026-12-09 18:1x（**T-132 同步策略修订 + 服务端迁 Java 21 + 登录体验重做**——用户四点批注全落地：①对账改两段式「先拉后判」修「A 老版本以本地为准」缺陷 ②服务端迁 **Java 21/Spring Boot3/MyBatis-Plus**（yudao 分层范式，裁到登录+数据库）落**腾讯云 MySQL**，协议 wire 不变 ③长轮询 /sync/wait 秒级唤醒（实测服务端→桌面 1.9s）④登录·注册·改密三弹窗+已登录账号卡；Java 测试 34/34 绿 + 桌面 ctest 146/146 绿 + 生产重链 0 警 + **MySQL 上注册→18 条上云→墓碑传播全链真机复验**） · Agent_20261209150500







## 项目快照

> 维护智能体：Agent_20261116165900

- **项目名称**：GoodyBox（T-086 定名；前身线：MySnipaste → Snipaste → GoodyBox；T-101 全库与数据身份统一洗名）
- **一句话描述**：Windows 全局实用小工具箱（常驻托盘、热键唤起、功能模块可拔插）——当前内置区域截图 + 本地离线 OCR（RapidOCR）+ 大模型翻译（OpenAI 兼容 / Anthropic 双协议）+ 贴图 + 活动监控（键入/时间线/OCR 快照本地日志）+ GAH 自研智能体管家（T-108：always-on 侧车 + 侧边栏网页（T-120 三分区）+ MCP 九模块 31 件域工具）+ 桌面日历与代办提醒（T-054/T-088，照搬 E:\rlqd 注入机制）+ 收纳盒（桌面图标整理）+ 全盘文件秒搜（T-093，Everything 式 Alt+Q），持续新增小工具
- **仓库布局（T-129，2026-12-09 起父目录式）**：F:\GoodyBox 为父目录（非 git 仓），下辖三仓——`desktop\`（本仓，cyling250/goodybox）、`mobile\`（goodybox-mobile 骨架）、`server\`（goodybox-sync-server 骨架）；三端同步需求书 [requirements/20261209-todo-cloud-sync-prd.md](../requirements/20261209-todo-cloud-sync-prd.md)（§13 决议记录）
- **开源协议**：GPL-3.0（2026-09-02 由 Apache-2.0 变更；衍生作品必须同协议开源，闭源商用不被允许）
- **当前版本**：0.6.1。版本号在**两处**需同步改：`CMakeLists.txt` 的 `project(... VERSION ...)`（经编译定义 `GOODYBOX_VERSION` 供托盘「关于」与更新检查取用）与 `packaging/GoodyBox.iss` 的 `#define MyAppVersion`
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
  - **功能模块**（`app/IFeatureModule` + `FeatureRegistry` + `AppServices`）：截图 CaptureModule / 贴图 PinModule / 划词翻译 SelectionTranslateModule / 活动监控 ActivityMonitorModule / GAH 智能体宿主 GahModule（T-108：拉起/保活自研侧车 gah/）/ agent 收件表 AgentInboxModule（T-108 M2：手动指令卡/排空/死信）/ agent 发件箱 AgentOutboxModule（T-108 M2：outbox watcher/节流）/ 桌面日历 CalendarModule / 收纳盒 BoxModule / 全盘秒搜 SearchModule（T-093）/ 待办云同步 SyncModule（T-130，默认关）十一个自包含模块（`app/modules/`），各自注册热键、管理自己的窗口/钩子/事件过滤器（托盘菜单由组合根收口为设置/关于/退出）；MainWindow 是组合根（托盘 + 服务装配 + 模块注册 + 设置/关于/退出）。模块间互不 include，跨模块交互经 AppServices 能力槽（`captureActive`/`captureIntercept`/`lastCaptureRect`）与共享服务槽（`ocr`）；跨进程生效经 ExternalSyncWatcher dirty 协议（settings/calendar/box）；设置保存后组合根经 `AppServices::settingsChanged` 信号广播，有缓存外观的模块各自重应用。**拔插功能 = 组合根删一处 add() + CMake 删一个目标**；数据路径唯一出口 `core/paths/Paths`（P1-1，收口不改值：calendar/box 维持单层 env 口径）（DSH 已退役摘除，T-108）
  - `app/MainWindow`（QObject，非窗体）＝应用控制器：系统托盘 + 模块装配
  - 截图主流程：`CaptureWindow`（全屏画布式编辑，内部按控制器拆分：SelectionController / AnnotationEditor / ToolDrawingController / TextEditingController / OcrController / OutputController）→ OutputController 产出到剪贴板/异步保存（编码落盘走线程池，会话指纹守卫）→ PinWindow 贴图（构造注入应用级共享 `RapidOcrService`，OCR 子进程全局唯一；OCR 面板/动效经 `OcrHostCallbacks` 窄接口注入 OcrController，CaptureContext 保持纯画布/选区共享态）
  - OCR 流程：OcrController → `RapidOcrService`（子进程）→ 识别文本以文本框覆盖画布，或打开 `OcrPanel` 文字栏；T-047 起监控快照取文升级——`UiaTextReader`（STA worker UIA：TextPattern→ValuePattern、IsPassword 判密、进程对号防串窗）为主路记 source:"uia"，截图+RapidOCR 兜底记 source:"ocr"（uia/ocr 双基线隔离）；`ClipboardListener` 增 clipboard.jsonl 流（300ms 防抖/OwnWriteGuard 自写排除/高熵打码/前 64KB 哈希去重）
  - 翻译流程：`Translator`（大模型 API，提示词=基础指令+领域/术语表；CaptureWindow 内嵌一例服务截图翻译，SelectionTranslateModule 内一例服务划词卡片，各自单消费者）→ OcrPanel（截图翻译）或 `TranslateCard`（划词翻译卡片，全局仅一张）；`SelectionTranslator` 负责模拟 Ctrl+C 抓取选中文本；目标语言在两处入口共享并持久化（`translate/targetLang`），切换即记忆；源语言不记忆，每次新任务重置为自动检测；语言显示名↔代码映射统一在 `core/translation/Languages.h`
  - GAH 流程（T-108，M3 起 DSH 已退役）：GahModule 宿主——系统 node（≥24）拉起 gah/ 侧车（GAH_HOME=%LOCALAPPDATA%/GoodyBox/gah 独立家），stdout 捕获「gah gateway: <url>?token=」行，60s 看门狗+pidfile 孤儿收口；**凭据经环境变量注入不落盘**（DEEPSEEK/GLM 双名同值=translate/apiKey，用户决议同源）；**Ctrl+G 唤起智能体网页**（七栏目，浏览器），Ctrl+Alt+G 手动指令卡派活；agent 收件表（%LOCALAPPDATA%/GoodyBox/agent/inbox.json）60s 排空批≤4 投网关 /wake，失败退避 1m/5m/15m 三次进死信→托盘角标（D3）；发件箱 watcher（gah outbox/→防抖→安静时段+日上限节流→托盘气泡→sent/ 台账）；**三件套 GoodyBox 定时器接管**（每小时记录归纳/每日月报探查/每小时待办管理，判定纯函数agentharness::dueScheduledTasks，lastFired 持久 bookmarks 防重跑，prompt 模板唯一归属 AgentInboxModule常量区）；agent 经 goodybox_mcp_<模块>.exe 九件套（T-120 拆分，GAH McpHub 按模块拉起，31 件域工具）写 digest 约定路径，桌面日历消费链不变；DSH 残留进程启动 5s 后台 sweep 清场（@deepseek-ai 标记认亲，已实测零残留）
  - 标注数据模型与渲染在 `core/annotation`（AnnotationCanvas / AnnotationItem / AnnotationPainter），UI 工具在 `ui/capture/tools`（ToolBase + ToolFactory + 各工具类）
- **目录含义**：
  - `src/main.cpp` — 程序入口
  - `src/app/` — 应用外壳（组合根）：MainWindow（托盘 + 模块装配）+ `IFeatureModule`/`FeatureRegistry`/`AppServices` 基础设施；CMake 目标：`goodybox_app_infra`（基础设施，可执行与测试共链）+ `goodybox_module_<id>`（每功能模块一个静态库，含其界面库）+ 聚合 `goodybox_modules`（T-036 起「拔插=删一个目标」字面成立）
  - `src/app/modules/` — 功能模块（capture 截图 / pin 贴图 / selectionTranslate 划词翻译 / activitymonitor 活动监控 / calendar 桌面日历 / box 收纳盒 / search 全盘秒搜 T-093 / gah GAH 宿主 T-108 / agentInbox 收件表 T-108 M2 / agentOutbox 发件箱 T-108 M2 / sync 待办云同步 T-130），各自自包含（共十一个，同 :34 功能模块清单）
  - `src/core/` — 核心域静态库 `goodybox_core`（annotation 标注模型与渲染、box 收纳盒域、calendar 桌面日历域（农历/节气/节日、布局命中、任务与设置 JSON 存储，T-054；**代办提醒调度纯逻辑 TodoScheduler，T-088**）、capture 多屏捕获与窗口检测、hotkey 全局热键与全局鼠标钩子、monitor 活动监控（键盘钩子/文本镜像/输入状态机/前台跟踪/OCR 快照管线/UIA 取文与剪贴板流/JSONL 存储，T-045/T-047/T-066）、ocr OCR 服务、paths 路径单一出口（P1-1）、**search 全盘秒搜域（T-093：FileIndex 内存索引/SearchQuery 解析与纯匹配/UsnJournal $MFT 直读+USN 增量/SearchEngine worker 引擎/SnapshotSearcher MCP 免线程查询器）**、settings 设置、translation 翻译与划词翻译、update 自动更新（Release 检查/下载器/静默装编排，T-077）、**sync 待办云同步域（T-130：SyncTypes 协议映射与 ai 滤网/SyncState 镜像+pending+游标持久化/SyncEngine detect-apply-push 纯函数）**）；旧 assistant Goody 助手域已随 T-074 删除批退役
  - `src/ui/` — 界面层按功能分库：`goodybox_ui_theming`（T-069 Fluent token 底座：FluentTokens/fluentTheme 明暗双套+通用 QSS 生成器+applyFluentWindowChrome，**全部 UI 配色唯一来源**，新窗口接法见 FluentTheme.h 头注释）/ `goodybox_ui_capture`（截图画布+工具栏+OCR 面板）/ `goodybox_ui_pin`（贴图窗口）/ `goodybox_ui_translate`（划词翻译卡片）/ `goodybox_ui_settings`（设置对话框：T-069 起左导航+SettingCard 分组卡片+ToggleSwitch，即时生效），`goodybox_ui_calendar`（桌面日历：共享内存画布/渲染器/宿主控制器/**代办面板 CalendarTodoPanel + 提醒弹窗 TodoAlertDialog**，T-054/T-088）/ `goodybox_ui_box`（收纳盒：BoxPanel/渲染器/调整覆盖层）/ `goodybox_ui_search`（T-093 全盘秒搜：Spotlight 迷你搜索框 SearchWindow，引擎在 core/search）/ `goodybox_ui_shared`（DesktopSurfaceHost 贴壁纸表面宿主等；DesktopStack Z 序协调器已随球退役），聚合为 INTERFACE 目标 `goodybox_ui`
  - `src/mcpserver/` — GoodyBox MCP 能力桥（T-074 建，**T-120 域拆分**）：9 个模块 stdio server exe `goodybox_mcp_<模块>`（calendar日历5/todo代办5/activity活动3/box收纳盒3/translate翻译1/system系统3/capture截图识别4/search秒搜1/digest摘要6，共 31 件，前缀钉 `goodybox_*`，见移交备忘⑦；改名 5 件走 mcpNormalizeToolName 别名兼容）；工具本体在 `goodybox_mcpserver` 静态库（McpTools 纯函数 + McpToolsDomain 单表注册表 + McpModules 模块目录与公共泵，归属按名前缀派生），薄入口 module_main.cpp 经 GOODYBOX_MCP_MODULE 宏注入模块 id；由 GAH McpHub 经 stdio 按模块拉起
  - `src/hook/` — 桌面日历 Explorer 注入 DLL 源码 `calendar_hook.cpp`（纯 Win32，CMake 目标 `goodybox_calendar_hook` → `GoodyBoxCalendarHook.dll` 与 exe 同目录，T-054）
  - `tests/` — QtTest 域逻辑单元测试（ctest 运行，`GOODYBOX_BUILD_TESTS` 默认 ON；142 用例（QtTest Totals，含 2 自动槽；T-130 后口径：+同步域五用例））
  - `src/resources/` — qrc 资源与图标：`app_icon.svg` 为应用图标源文件（「破框而出」设计，托盘/窗口图标直接引用，见 T-026）；`icons/` 为 24×24 工具条线性图标（svg）
  - `scripts/` — 第三方依赖一键下载脚本（install_qt.py / install_rapidocr.py / install_zxing.py / install_webview2.py；install_paddleocr.py 为旧引擎遗留备查），走本机代理 `127.0.0.1:17890`
  - `gah/` — GAH 智能体内核（T-108：Node/TS 侧车，唯一运行时依赖 @modelcontextprotocol/sdk（MCP SDK），Node≥24 原生跑 TS；provider/loop/tools(围栏+ask_user+schedule_wake)/mcp(McpHub 多 server + 九模块目录镜像 + 31 件域工具)/session(inbox 取即认领+drainer 单飞+store AppendLog)/usage(cost 估价+budget 预算闸+authError)/dream(做梦 v1：collect 收集切块/prompts 计划执行提示词/dream 两段式编排/state 游标)/gateway(chat·task·question·wake·feed·events·provider·mcp CRUD·usage/daily·dream 三端点)/compaction/spill 主动闸/skills/prompt 分层 + web/ 侧边栏单页（T-120 三分区+智能体设置页用量费用卡+上下文页做梦卡）+ admin/ 管理面模块 + vitest 222 用例；家目录 %LOCALAPPDATA%/GoodyBox/gah；模型 API 真源=家目录 config.json provider 节（T-120 网页唯一编辑口，env 兜底）；无历史定时 run 转录写 autolog/（按日分文件 30 天自清），主时间线只留对话与手动派活）
  - `tools/` — 第三方绿色套件（qt / rapidocr / zxing；DSH 时代的 node/dsh 已随退役摘除），不入库，由脚本生成
  - `packaging/` — Inno Setup 6 安装包脚本 `GoodyBox.iss`（T-086 改名；AppId 沿用发版历史 GUID 保证升级链连续），打包源为 `build/Release` 整目录，`Excludes` **逗号**分隔排除单测程序与开发/运行残留（`GoodyBox.ini` 含 API Key 严禁入包、webview2-data、tempGoodyBox、crash、`*.pdb`、调试日志、dsh_poc.exe；T-080 收口，P-078/P-079）；`GoodyBox.ico` 不再手工维护，由 `scripts/make_ico.py` 从 app_icon.svg 生成（Edge 渲染 512 主图 → Pillow 合成 7 帧，见 T-026）
  - `dist/` — 安装包输出（已忽略；仅保留最新一个安装包，发新包后删旧包）；**C 机（E:\goodybox）**现存 `GoodyBox-Setup-0.6.1-20261203_0117.exe`（12-03 发版包 97,976,742B，即线上 v0.6.1 资产；按推断不含二维码识别，见 P-116，用户裁决暂不重出、留给下个版本）；旧档另记旧品牌包 `GoodyBox-Setup-0.5.1-20261119_1618.exe` 存于某机 dist/（未标机器，12-05 未复核）；v0.6.0 的 Release 资产已随旧仓删除消失
  - `temp_scripts/` — 一次性脚本与中间产物（不入库）
  - `build/` — CMake 构建输出（已忽略；`build/Release/` 有完整可运行产物，含 Qt 运行库、rapidocr/ 引擎、九个 `goodybox_mcp_<模块>.exe`）
- **性能红线（新增功能必查——本项目「卡」的根源是踩主线程红线，不是功能数量；基线实测：启动 54~66ms、主进程 ~35MB、OCR 子进程 ~775MB 懒启动 + 3 分钟空闲自动回收）**：
  1. GUI 线程红线：跨进程枚举（UIA/Win32 树）、网络、磁盘 IO、大图缩放/编码**禁入主线程**。线程化警惕 moveToThread 对带 parent 对象**静默失败**（P-025），线程化后必须验证确实在别的线程执行
  2. 全局钩子按需装卸：WH_MOUSE_LL 等系统级钩子禁止常驻，用完即卸（先例：GlobalMouseHook 仅卡片显示期间安装）。**豁免条款（T-045，用户 2026-11-09 批准）**：活动监控开启期间 WH_KEYBOARD_LL / 共享 WH_MOUSE_LL 允许常驻——前提：钩子回调零耗时只做入队；打码判定/文本翻译/磁盘写/OCR 全部在事件循环或 worker；设置关闭时立即完全卸载
  3. 共享服务回包必须带归属防护：多消费者共享单例（OCR 服务）时，回包处理前校验请求归属（先例：OcrController::m_ocrPending + PinModule SingleShotConnection）
  4. 覆盖层绘制必须脏矩形：paintEvent 新增动态元素一律 update(新旧矩形并集)，禁止全屏 update()（先例：取色卡片/扫描线/智能高亮）
  5. 重资源用完即释放：会话级大缓冲退出即清空（先例：m_baseScaled）；子进程类资源空闲自动回收（先例：PaddleOcrService 3 分钟回收）
  6. 模块 init 只装配：重资源懒加载，启动路径禁网络/磁盘重 IO
- **常用命令**：
  - 安装依赖（新机器必做，需代理）：`python scripts/install_qt.py`、`python scripts/install_rapidocr.py`、`python scripts/install_zxing.py`（不装 zxing 则二维码识别编译为不可用，P-116；智能体功能另需系统 Node ≥24 与 gah/ 下 `npm install`）
  - 配置：`cmake -S . -B build -G "Visual Studio 18 2026" -A x64`（本机 VS 2026，见坑 P-013；换生成器前必须删除 build/）
  - 构建：`cmake --build build --config Release`（POST_BUILD 自动 windeployqt / 剔 D3D 三件 / 部署 VC 运行库 / 拷 rapidocr/。**构建前先结束 GoodyBox.exe 与 RapidOCR-json.exe 两个进程**，见坑 P-008；GoodyBox 须走托盘优雅退出、勿 `taskkill /F`——强杀会让钩子 DLL 成孤儿，数分钟后可致 explorer 闪退，见 P-080；**dsh 官方桌面端在跑时 mcp_server exe 被其 mcp-manager 占锁（P-075/P-081），验证走旁路目录 `build-check`（已 .gitignore，可增量复用）**；**勿加 `--parallel`**（多个 windeployqt 并发部署同一目录会争抢文件，见 P-117）；**补装 `tools/` 依赖后必须显式重跑配置**（新目录出现不触发自动重配，见 P-116））
  - 测试：TS 侧 `cd gah && npx vitest run`（222 用例）+ `npx tsc --noEmit`；C++ 侧 `ctest -C Release --test-dir build --output-on-failure`（142 用例：域逻辑 QtTest——标注画板/日历农历与布局与存储与**代办调度与三色状态**/监控镜像与状态机/上屏 diff/翻译 think 清洗/更新版本比较/截图历史过期与标注/日历损坏档自愈/**MCP 代办五工具**/MCP 入参校验/默认文件名/路径出口/预置 JSON 纯函数/**托管两件套注入与开关同步**/托管任务升级/**全盘秒搜四用例**/**CRON 镜像与收件表坏档**/**内置任务 prompt 生成**/**activity_daily 时间窗**/**同步域五用例**等，全清单见 tests/domain_tests.cpp 用例名；**跑前先查 GetAsyncKeyState 无 Ctrl/Alt 残留**，见 P-046；生产在跑时 C++ 验证走 `build-check` 旁路树）
  - 运行：`build/Release/GoodyBox.exe`
  - 调试退出（T-108，优雅、与托盘「退出」同链）：`build/Release/GoodyBox.exe --quit`（/quit 同认；taskkill 强杀仍是红线 P-080）
  - 性能基线：`python scripts/perf_baseline.py`（启动耗时+内存采样，追加 temp_scripts/out/perf_baseline.jsonl；发版前跑一次对照历史）
  - 打包：`"D:\Inno Setup 6\ISCC.exe" packaging\GoodyBox.iss`（ISCC 6.7.3；输出 `dist/GoodyBox-Setup-<版本>.exe`）
  - Python 环境：项目根 `.venv`（Python 3.14，uv 管理；C 机 Git Bash 的 uv/cmake 已在 PATH，python 用 `uv run`；11-30 旧机记录 Git Bash 无全局 python，兜底绝对路径 `D:\CMake\bin`、`D:\uv` 或临时 PATH）
  - UI 实拍冒烟脚本：`temp_scripts/script_ui_review_20261101.py`（模拟 F1 + 拖选区 + ESC，存 out/*.png）
- **当前状态**：远程 = `cyling250/goodybox`（master 已推至 **dd2af0b**=T-127 批 4 补遗（做梦网页卡），其下 7ade407=真机观察入档 / 2f7fce4=批 4 做梦 v1 / d9e21a9=批 3 记账熔断 / c991d50=批 2 C++ 两件套 / 37e5a9a=批 1 TS 止血 / 0b8073f=蓝图文档 / 0cd4174+49c9120=T-126 运行 #5；2026-12-07 用户令「推送」一次性上库；v0.6.1 正式 Release 已线上（12-03 经 API 发布；该包不含二维码识别，P-116 推断，用户裁决暂不重出）；**架构改造 Phase 1+2 已落地**（T-084/T-085；Phase 3 bundle 化待动工条件）；T-078 M2 安装器编排已由 T-083 应用内安装向导替代；T-104 网页版 DSH→T-108 GAH 全链落地（DSH 退役）；本机生产 = master 9158fce 全量重链（12-09 14:54 T-129 迁移重链，0 警）+侧车跑 repo gah（14:5x 拉起：宿主 19204+侧车 33284，路径 F:\GoodyBox\desktop\build\Release；**原「待托盘退出串行重链」随本次全量重链结清——T-126 批 A/B/C+T-127 批 2+T-128 批 1/4 已全部编入生产**）；验证基线 **vitest 238 绿 / ctest 137 槽绿**（12-08 合并树实测：恰两线并集 222+16/124+13；build-check 旁路，0 代码警告）；**T-130 同步模块已落码未编入生产**（12-09 build-check 实测 ctest 142 槽全绿，生产 exe 仍是 9158fce 重链产物，待用户优雅退出后串行重链）；无 CI；OCR/zxing 引擎缺失时不阻断构建（运行时提示不可用/二维码不可用）；诊断探针已门控（`GOODYBOX_PROBE=1` 才装配）；**C 机生产实例 28224 在跑（宿主 12-05 23:5x 拉起；侧车两度重启 2340→12364→41972，看门狗补拉实证）**；Esc 卡死 bug（用户报修）取证探针就绪待复现（temp_scripts/script_20261205_205800_capture_esc_probe.py）

## 历史任务

### T-132 同步策略修订 + 服务端迁 Java 21 + 登录体验重做
- **执行智能体**：Agent_20261209150500
- **结果**：✅ 用户四点批注全落地：①同步策略两段式「先拉后判」（LocalDiff confirmed/unbaselined + finalizeUnbaselined）修「A 老版本以本地为准压掉服务端新版本」缺陷；离线先增后删无痕、已上云删除墓碑传播、首同步服务端为准收编——四个策略专项单测锁死；②服务端迁 **Java 21 + Spring Boot 3.3.4 + MyBatis-Plus + 腾讯云 MySQL**（server 仓提交 5127e40，yudao-mini 分层范式裁到登录+数据库，Node 版留档 bcb9cb8；协议 wire 不变桌面零改动），SpringBoot 集成测试 **34/34 全绿**（H2 MODE=MySQL）+ 腾讯云 MySQL（goodybox_sync 库）连通实证；③长轮询 `/sync/wait`（DeferredResult 挂单 + push 唤醒 + 指数退避重挂，5min 定时器降级安全网），**真机实测服务端落库→桌面收下 1.9s**，墓碑传播全链复验；④登录·注册·改密三弹窗 + 已登录账号卡（token 持久化 ini，401 自动掉登录态）；桌面 build-check **ctest 146/146 绿** / 生产重链 0 警（exe 18:01）
- **相关坑**：P-125 ｜ 联调：MySQL 上重注册（Xiaopenggu deviceId=2）→ 18 条重上云；Node 版 SQLite 数据不迁移（桌面状态归零重推替代）；mysql-probe 探测账号留在云库无害
- **验证**：Java/MySQL 服务常驻 127.0.0.1:18080（邀请码 GB-2026）；两仓产物均未推送（server 已提交 5127e40，桌面工作树待令）

### T-131 服务端 MVP 本地落地（接口逐个实现+逐个测试，Windows 模拟）
- **执行智能体**：Agent_20261209150500
- **结果**：✅ server 仓全装配——Node24+TS 原生+node:sqlite（对齐 gah 零运行时依赖）：httpd（路由表/1MB 收口/Bearer 鉴权/错误契约）+ auth（scrypt/token 哈希/限速 10 次/分纯函数/register·login·logout·password·devices·吊销）+ sync（pull 游标增量+push LWW 幂等+时钟收编 5 分钟+墓碑清扫）+ push（token 注册+每分钟到期扫描，sender M4 接）+ backup（VACUUM INTO+14 天轮换）+ main 三周期任务；**vitest 41 用例全绿**（六文件逐接口：401 不区分用户名密码防枚举/重复吊销 404/时钟收编/分页/多用户隔离/双客户端对拍）+ tsc 干净；**真实例冒烟 13 项全过**（temp_scripts/script_20261209_smoke_sync_server.mjs，桌面 SyncClient 线上格式互通实证）；protocol.md 回改 rev/404/413/logout 语义；gen-cert.sh/backup.sh/deploy.md 部署件就绪
- **相关坑**：无新增 ｜ 联调：**真机验收通过（12-09 17:0x 用户手动）**——服务端拉起 127.0.0.1:18080（invite=GB-2026，data\ 常驻）+ 生产重链（exe 16:46>源码，0 警）拉起后，用户设置页手动注册登录：users=1（Xiaopenggu）/devices=1（DESKTOP-OFO6AHQ·默认设备名链路生效）/items=18 全上云；桌面 state.json cursor=18·mirror=18·**pending=0** 与服务端 MAX(rev)=18 互证；请求链 register 92ms→pull→push 519ms 全 200；pywinauto 自动化脚本备查（temp_scripts/script_20261209_sync_acceptance.py，托盘溢出弹窗三坑已修未走完）
- 踩坑拾遗：SQLite `changes()` 计匹配行非变更行（重复 UPDATE 同值仍 1）→ 吊销 SQL 加 `revoked=0` 条件使重复吊销明确 404

### T-130 桌面端待办云同步（M2 先行，服务端代码搁置）
- **执行智能体**：Agent_20261209150500
- **结果**：✅ 协议真源 protocol.md v1 落 server\docs\（服务端零代码）；桌面全链落地——core/sync 纯域（SyncTypes 协议映射+ai 滤网 / SyncState 镜像+pending+游标持久化 .bad 留证 / SyncEngine detect-apply-push 纯函数）+ SyncModule（目录监听指纹→3s 防抖→先拉后推对账、5 分钟定时、启动 8s 首拉、401 清凭据、关=行为不变）+ SyncClient（QNAM 异步+自建 CA 钉扎+15s 超时）+ CalendarPanel syncPrepare/syncApply 两槽（任务库唯一读写口，不旁路直写 tasks.json）+ 设置页「同步」页（开关/地址/CA/登录注册/状态行 1s 轮询/立即同步）；ctest 137→**142 全绿三连跑** / 0 代码警告
- **相关坑**：P-124 ｜ 验证：build-check 旁路树（生产 exe 未重链，C++ 同步代码未编入生产；真机对拍待服务端 M1）

### T-129 三端同步立项 + 父目录式三仓重构
- **执行智能体**：Agent_20261209144750
- **结果**：✅ 需求单+需求书落盘（三端三仓/服务端 Node+TS/CVM 自建/荣耀 App/条目级 LWW 同步协议）；F:\GoodyBox 父目录式重构——本仓 19 条目整搬 desktop\（HEAD 9158fce 完好）、mobile\server\ 骨架仓 git init；生产实例优雅退出→ini 保全→stale build 双树清→重配全量重链（0 警，14:54）→ini 回填→拉起（宿主 19204+侧车 33284）；T-126/127/128 已提交 C++ 首次全部编入生产
- **相关坑**：无 ｜ 需求：[requirements/20261209-todo-cloud-sync-prd.md](../requirements/20261209-todo-cloud-sync-prd.md)（§13 决议记录）

### T-128 /optimize 并行运行（#4 增量复审+装配层深挖+测试文档 UI 三域；511602f 基线独立线，原编号 T-124）
- **执行智能体**：Agent_20261208135508
- **结果**：✅ 7 修改批+主档批全部「修改→独立验收」闭环零回滚（批 7 一次返工复验通过）：本线 vitest 154→170、ctest 119→132 槽；GAH 稳健安全六修（gateway 写头后抛收口/contextAdmin 落账兜底/webstate 原子写/AGENTS 32KB 字节口径/env 白名单 14 键（代决）/fs 写上限）+行为闭环二修（tool-call 先发、信号关停收口）+C++ 五项（孤儿收口命令行核验（代决）/收件表淘汰序/DSH 清场一次性化/hook 日志截断/关于框文案）+网页 UI 四项+打包链（pack_gah_runtime.py+iss 摘遗物+版本单源）+README/design 失真修正；12-08 与远端 T-125~T-127 合并（改号 T-128/坑 P-123/台账运行 #6），合并树 vitest 238 / ctest 137 全绿
- **相关坑**：P-123 ｜ 台账：[docs/optimization/ledger.md](../optimization/ledger.md)（运行 #6 节：逐批明细/代决清单/合并说明）

### T-126 /optimize 运行 #5（GAH 双缺陷根修 + 坏档 .bad 双端收口 + 防御加固 + 测试网 174/122）
- **执行智能体**：Agent_20261205202308
- **结果**：✅ 五批全验收零回滚（批 1~5 见台账运行 #5 节）：R5-08 总开关关→再开引擎死亡根修、R5-09 events 截断非法 JSON 致网页动态页 400 根修、inbox.json/config.json 坏档 .bad 留证（双端同纪律）、shell 杀树守卫/safeName 加固/readBody 400 可达/queueSummary 收编、测试网 vitest 154→174 + ctest 119→122（含 CRON 双端镜像清单）、README 4 处与三份历史文档状态横幅
- **相关坑**：P-105 追加二次实锤 ｜ 台账：[docs/optimization/ledger.md](../optimization/ledger.md)（运行 #5 节：逐批明细/过滤清单/待用户决策）

### T-125 P-117/P-118 根修（MCP 模块 windeployqt 跳过 D3D 部署 + 多参 arg 占位符对齐）
- **执行智能体**：Agent_20261204234500
- **结果**：✅ CMake 给 9 个 `goodybox_mcp_<模块>` 的 windeployqt 加 `--no-system-d3d-compiler --no-system-dxc-compiler`（串行全量重链后 D3D 三件残留为零，构建日志实证）；`SettingsDialog::applyTheme` 占位符改回 `%1`~`%8` 连续并对齐 8 个实参（设置页配色恢复 12-04 批二之前的映射）、`CalendarTodoPanel`「全天」按钮模板改 `%1`/`%2`（选中色＝暖强调色，原始意图）；全库多参 arg 扫描仅此两处真命中；验证 0 代码警告 / ctest 119 无跳过 / vitest 154；重链拉起 PID 31836 + 侧车 34824
- **相关坑**：P-117/P-118 ｜ 细档：无（两条坑条目的根修行 + git 提交自足）

### T-124 C 机依赖补齐与 511602f 重建（zxing 漏装收口 + 三坑入档）
- **执行智能体**：Agent_20261204234500
- **结果**：✅ C 机拉取 0fcdb0d..511602f（29 提交，T-109~T-123）并重链；补装漏装的 zxing v2.2.1 后重建，二维码识别恢复；验证 tsc 干净 / ctest 119 无跳过 / vitest 154；GoodyBox 拉起常驻（PID 33648 + 侧车 29120 + 九模块 MCP）；旧 goodybox_mcp_server.exe 孤儿产物与被放回的 D3D 三件已清
- **相关坑**：P-116/P-117/P-118 ｜ 需求：[requirements/20261205-c-machine-deps-zxing-rebuild.md](../requirements/20261205-c-machine-deps-zxing-rebuild.md) ｜ 细档：无（本条与三条坑条目自足）

### T-123 /optimize 运行 #4（GAH 子系统与 T-109~T-122 增量全审）
- **执行智能体**：Agent_20261204200000
- **结果**：✅ 十批+补丁批全部「修改→独立验收」闭环零回滚（批 4/批 7 各一次返工复验通过）：vitest 108→154、ctest 116→119 槽；GAH 稳健+安全十修与数据完整性三修、gateway 43 路由注册表化、main.ts 按域拆分（1022→647 行+admin/ 五模块）、双端 UI 八项原则落地、README 11 处与代码侧 6 处失真修正
- **相关坑**：无新增 ｜ 台账：[docs/optimization/ledger.md](../optimization/ledger.md)（运行 #4 节：逐批明细/过滤清单/待用户决策）

### T-122 AI 待办标记与提案裁决（承接 T-121 诊断的功能落地）
- **执行智能体**：Agent_20261203163000
- **结果**：✅ 用户需求+三条批注全落地：①CalendarTaskItem.ai 字段（JSON Ai），todo_add 落盘强制打标，日历渲染/代办面板/内容搜索/提醒扫描四处过滤（AI 待办用户不可见不弹提醒；MCP todo_list 输出 ai 供 agent 自管）②todo 四改类工具提案制（reason 必填缺则 isError 自纠→提案文件 dataRoot/todo-proposals→touch todo-proposal.dirty→watcher 新信号→MainWindow 5s 防抖→TodoProposalDialog 逐条裁决【认可(apply 落盘)/继续保留/其他提示(回注 agent)】；关闭 10 分钟冷却；48h 过期清理）③kTodoPrompt 重写（去宁少勿滥倾向/防幻觉铁律「改后必须 todo_list 复核引用 id」/判断用户已完成提完成提案/用户条目不告而删禁令）④core 新 TodoProposal 协议单实现（两侧共用）；批三侧栏两修同批（悬停压条 z-index+差异化 margin）
- **相关坑**：P-113/P-114/P-115｜ 需求：[requirements/20261204-todo-ai-proposal.md](../requirements/20261204-todo-ai-proposal.md) ｜ 细档：[handover/t122_ai待办提案裁决.md](handover/t122_ai待办提案裁决.md)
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
> 编号断档说明：T-042~044/048/051-053/061/064/067/069-072/074/081/092/117 与 P-028/030/036/037/040-053/085-087/100 等缺号系历史会话跳号——T-117 已于 2026-12-06 全库考证（git log + 全文档 + 归档册）零命中，非漏档。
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

> 维护智能体：Agent_20261205202308

**三端待办云同步（T-129 立项；桌面 M2=T-130 ✅、服务端 M1 本地=T-131✅→迁 Java=T-132 ✅，待 CVM 上机）**
- 决议：三仓父目录式（desktop\mobile\server）；服务端 **goodybox-sync-server=Java 21+Spring Boot3+MyBatis-Plus+腾讯云 MySQL**（T-132 起，yudao-mini 分层范式裁到登录+数据库；Node 版留档 bcb9cb8）；移动端 goodybox-mobile=Kotlin+Compose、荣耀单端、minSdk 26+；协议=条目级 LWW+游标增量+90 天墓碑+**长轮询 /sync/wait 变更唤醒**（v1.1）；首同步以服务端为准收编（v1.1）；ai 条目不出桌面、Notified 不同步
- 已完成：需求单+需求书（§13）；**T-130 桌面端全链**（ctest 142 绿）；**T-131 Node 版 MVP**（vitest 41 绿+真机验收 18 条上云）；**T-132 策略修订+Java 迁移+登录重做**（Java 34 绿+MySQL 连通+桌面 146 绿+长轮询实测 1.9s+生产重链 0 警）——细节见三历史条目
- 待用户：①CVM 上机=M1 收官（照 server\docs\deploy.md：JDK21 jar+systemd+TencentDB；证书 gen-cert.sh）②两仓推送/首推待令（server 已提交 5127e40；桌面工作树未提交）③M4 前注册荣耀开发者账号（个人实名，含包名+签名指纹）④移动端 M3 动工待令（android-emulator preflight 先行）
- 关键上下文：协议真源=server\docs\protocol.md（**v1.1**）；本机常驻=Java/MySQL 服务 127.0.0.1:18080（邀请码 GB-2026，账号 Xiaopenggu deviceId=2，18 条在云）+生产 exe（T-132 编入）；桌面同步写回收敛 CalendarPanel 两槽，变更检测=calendar 目录监听+两段式全量 diff，默认关；云凭据仅环境变量不入仓；荣耀推送 sender 注入点=M4（Java 版在 push 域扩展）

**T-128 /optimize 并行运行（✅ 7 修改批+主档批全验收；12-08 合并入 master）**
- 成果：测试网 vitest +16（写头后抛收口/contextAdmin 兜底/webstate 原子写/truncateUtf8Bytes 字节边界/env 白名单 14 键/fs 写上限/tool-call 时序/SSE 关停/空 args 双闸）；ctest +13 槽（OCR 回收与重启决策/剪贴板防抖决策/更新下载文案与残包/收件表淘汰序/DSH sweep 判定）；稳健安全（gateway 分发器 headersSent 收口不崩侧车、AGENTS 32KB 截断统一字节口径、fs 2MB 上限）；行为闭环（tool-call 先发=长工具时间线在飞可见、信号关停不等 SSE）；C++（孤儿收口命令行核验宁可不杀、收件表 200 上限终态先淘汰+pending 丢弃气泡、DSH 清场一次性标记、hook 日志 1MB 截断、关于框「Ctrl+G 智能体网页」+GAH 管家、弹性条豁免注释）；网页 UI（撤收件箱恒「加载中」孤儿面板、自定义 server 空 args 双闸、--err-border 收编、按钮 :active 回弹）；打包链（pack_gah_runtime.py+iss 摘 WebView2 死路径/dsh 遗物+版本 #ifndef 单源+README 登记）；文档（README 数据路径两级、两 design 状态行 T-104 退役注记）
- 合并口径：12-08 与远端 T-125~T-127 合并（本线原编号 T-124/P-116/运行 #5 撞号，改号 T-128/P-123/运行 #6）；冲突 7 文件手解——docs 取远端基底回植、loop.ts 取两线并集（tool-call 前置+主动闸）、测试四文件双方用例全保留；合并树 vitest 238 / ctest 137 / tsc 干净 / 0 代码警告
- 待用户：~~①托盘退出串行重链（两线 C++ 一并编入）→拉起~~ ✅ 已由 T-129 迁移全量重链结清（12-09 宿主 19204 拉起，T-126/127/128 全部 C++ 编入生产）②真机目验：收件箱无死面板、按钮按压回弹、关于框新文案、MCP 空 args、长 shell 时间线先发可见、开着网页 Ctrl+C 秒退侧车（开发场景）③发版提醒：ISCC 前先跑 scripts/pack_gah_runtime.py（dist 无有效 0.6.1 包）
- 遗留候选：gateway IIFE .catch 静默兜底可改留痕版；待用户决策沿用 20 项（本库 #5 线新 4+沉淀 16，本运行无新增）

**T-127 GAH 降成本 + 做梦架构（批 1~4 代码全落地 2026-12-06 凌晨；四笔独立提交未推送；待用户验收清单见下）**
- 目标：自动化工作流日成本 ¥6 → ≤¥1；两件套（归纳+待办每 2h、月报每晚）；离线做梦记忆整备。蓝图 [design/20261206-gah-cost-dreaming-blueprint.md](../design/20261206-gah-cost-dreaming-blueprint.md) ｜ 需求 [requirements/20261206-gah-cost-dreaming.md](../requirements/20261206-gah-cost-dreaming.md)
- 已完成（每批独立提交、独立验收零回滚）：**批 1** 37e5a9a TS 止血五修——取即认领+排空单飞（P-119）、无历史 run 走 autolog（R2）、时钟挪 user 尾（前缀稳定）、工具结果 8K 主动闸、压缩判据改末轮+落盘轮 1 轮带 system（P-120）、wake-chain 抖动修复；**批 2** c991d50 C++ 两件套（builtinTaskText 迁 agentharness 可单测、scheduleTick 读旧 bookmark 先于写新）+activity_daily since 尾部语义（P-121）+overrides/网页/设置页两键化；**批 3** d9e21a9 全量记账（usage_log 表五调用点）+估价（cost.ts 高峰 ×2）+预算熔断（两道闸只拦定时类、通知每日一条）+/usage/daily 网页面板；**批 4** 2f7fce4 做梦 v1（两段式+逐字证据校验+快照 7 份+报告+dream 三端点+网页做梦卡；`dream.enabled` 默认 false——手动验收后再开夜间）
- 验证口径：vitest 174→222 全绿 / ctest 122→124 全绿无跳过 / 0 代码警告 / tsc 干净（C++ 走 build-check 旁路）；真机——侧车 12-06 09:02 起吃批 1、09:33 起吃批 2~4 TS（看门狗补拉）；**10:00 整点观察通过**（temp_scripts/script_20261206_100400_observation.mjs 只读取证）：09:00 旧侧车实抓 P-119 双跑现行（同 runId 两次 run-started、两个 request_id），10:00 新代码两条目各**恰一次认领恰一次执行**、autolog 落两条 run-failed、session.jsonl 停在 09:00 零污染、runs 表无双行；**预算闸首战生效**——第一件真调 provider 吃 402 → 账户上锁，第二件被闸拦下零调用快速失败，托盘「通知-账户暂停」当天恰一条（已入 sent/），usage_log 0 行（402 无计费）
- 待用户：①**托盘退出→串行重链**（批 2 C++ 与 T-126 运行 #5 C++ 一并编入 exe）→拉起 ②充值后看整点行为与 DeepSeek 控制台请求数对比（批 1 验收的 10:00 部分已过，见下）③批 3 验收：跑一天后网页「用量与费用」卡与平台账单对账 ±20% 内；日预算默认 ¥2（config.json budget.dailyCny 可调，0 关）④批 4 验收：网页「上下文管理→记忆整备」点**立即做梦**跑一次看报告与 memory 改动，无误后改 config.json `dream.enabled=true` 开夜间 03:30（代决⑦先手动后自动）。⑤~~推送~~ ✅ 已推（12-07 用户令，9+1 笔上 origin/master=dd2af0b）
- 关键上下文：余额 402 中——新预算闸会让定时任务在 402 时**快速失败**（不再 3×重试白烧），账户锁当天只发一条「账户暂停」托盘通知；月报 21:00/做梦 03:30 默认值在 ScheduleCrons/dream 配置；批 5 可选项按代决暂不做

**T-126 /optimize 运行 #5（✅ 五批全验收 2026-12-06；已提交 49c9120 未推送；生产未编入待重链）**
- 成果（逐批明细见台账运行 #5）：批 A GAH 双缺陷根修（总开关「关→再开」死亡=R5-08；events 截断产非法 JSON 致网页动态页 400=R5-09，截断前移对象级 util/cap.ts）＋批 B inbox.json/config.json 坏档 .bad 留证双端收口＋批 C 防御加固七项（shell 杀树守卫/safeName 尾点尾空格控制符/readBody 400 可达/queueSummary 收编 countReview/死 if/三注释/migrateProviderFromIni .bad）＋批 D 测试网（wake 全链真子进程集成/writeOutboxFailure/防御分支用例/provider abort/CRON 双端镜像 9+13/gateway /run-events 真库路由）＋批 E README 四处与三份历史文档状态横幅
- 生效口径：**均未编入生产**（exe 未重链、侧车起于改动前）；build-check 旁路全绿 vitest 174 / ctest 122 / 0 代码警告
- 待用户：①推送（已提交 49c9120，待令）；②托盘退出后重链生产（C++ 批 A/B/C 编入 exe；侧车随启吃 TS 批 A/B/C/D）；③真机验证：设置页 GAH 总开关关→再开应恢复拉起、网页动态页对超长回复 run 可打开、坏档留证可目验（.bad 文件）
- **Esc 卡死 bug（用户报修，未修）**：F1 后未拖选且预选框未现时 Esc 无响应（开始菜单/自家界面高发，点一下才恢复）——静态排查已排除检测器卡死与 Esc 逻辑，主嫌=前台激活竞态（蒙层 activateWindow 时开始菜单等失焦即关窗口正在交接）；只读探针就绪（temp_scripts/script_20261205_205800_capture_esc_probe.py），**等用户复现一次取证后定修法**

**C 机（E:\goodybox）生产实例与 T-125（2026-12-05；实例状态见快照当前状态）**
- 12-05 22:10 explorer 崩溃（ntdll c0000409，P-105 二次实锤）前后 GoodyBox 静默退出（零日志零转储）；23:5x 已重新拉起（PID 28224 + 侧车 2340，exe 同 T-125 版，网关 60379）
- 待用户：①P-118 修后目验——设置页卡片说明文字次级色 `#CBCBCB`、卡片组背景非强调色，「全天」按钮选中态暖强调色；②P-105 二例已入档，候修 T-081（钩子 DLL 孤儿态根修）仍在候选；③下个版本发版前确认打包机 `tools/` 三件齐全（P-116）
- 本机自启注册表项未开（11-30 卸载安装版后沿用），需要时在设置页开启

**T-123 /optimize 运行 #4（✅ 十批+补丁批全验收；已单笔提交 d4ba4ca 并推送 2026-12-04）**
- 成果：测试网 vitest +46（provider 思考矩阵/剥离降级、gateway 43 路由+T-120 管理面 CRUD+上限 20、loop 开关钩子、config 迁移、跨语言镜像防漂移）；GAH 数据完整性三修（冷回填覆写 reply、chat failed 收口、JSONL 并发乱序）；GAH 稳健+安全十修（坏档兜底、MCP 子进程死亡感知+补拉、**自定义 server 环境白名单——API key 不再外泄第三方进程**、shell 超时杀树+stdin、grep worker 防病态正则冻结、压缩轮超时、events 4000 截断+30 天保留（主审代决）、webstate 缓存）；C++ 修复（队列摘要字段+读路径双修、孤儿收口杀前验映像名、TodoProposal QSaveFile+.bad 留证、ai 可见过滤/导出导入口径收口（导出滤 ai、导入剥离标记=主审代决）、提案冷却到期补弹）；gateway 注册表化+token 常量时间比较+safeName 加固；main.ts 1022→647 行拆 admin/ 五模块；网页 UI 八项（开关过渡/hex 保值收编/主按钮对比度 2.97→4.63:1/reduced-motion/自定义任务失败反馈/键盘导航/saveProvider 去重）；原生 UI（ManualCommandCard 色值收编 accentAmber、弹性条每帧缓存+滚动接线）；README 11 处+代码侧 6 处「三视图」旧文案
- 生效口径：✅ 已全部生产生效（2026-12-04 23:32：用户托盘退出→生产重链 exe 23:31>最后提交 23:27（P-103 口径，0 代码警告）→拉起 PID 18428→侧车 node 36592 随启吃到新 TS）；build-check 树全绿（vitest 154+ctest 119）
- 待用户：①Ctrl+G 过网页——开关拨杆手感/主按钮可读性/↑↓ 键切栏/自定义任务填非法 CRON 看失败提示；②设置页——导航弹性条、热键卡与对话入口卡新描述；③导出日历确认无 AI 条目；④看设置页状态行「队列 N·排定 M」计数恢复（此前恒 0）；⑤提案弹窗冷却 10 分钟后如仍有未裁决提案会补弹一次；⑥已提交推送（用户令「推送」，单笔 d4ba4ca 连同基线 4cba793 上 origin/master）
- 遗留候选：shell 工具默认放行/DSH 清场扫描收窄/CRON 不补跑口径三项待用户决策（见 ledger 运行 #4）；UI 纯逻辑抽测后置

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

> 12-02 时代真机验证块（T-104 网页版 DSH 终验 / T-105+T-106 /optimize / T-100 批 / T-095 代办卡片化 / 旧机 T-088~T-091 / C 机 Phase 1）→ [handover/archive/current-superseded-1202.md](handover/archive/current-superseded-1202.md)
> 12-02~12-03 覆盖验证块（可观测性+v0.6.1 发版 / 真机观察期）→ [handover/archive/current-superseded-1203.md](handover/archive/current-superseded-1203.md)
> 12-03 待验收清单（T-109 / T-110~T-115 逐项）→ [handover/archive/current-pending-acceptance-1203.md](handover/archive/current-pending-acceptance-1203.md)
**在途一：T-074 DeepSeek Harness 全量照搬（M0-M3 全部落码，待用户真机验收）**
- 验收手册 docs/20261122-t074-m3-acceptance.md 七项，待用户按步验收后结算（窗口形态以 T-078 后为准：唤起官方桌面端）；进度块全文 → [handover/archive/current-t074-progress-20261121-22.md](handover/archive/current-t074-progress-20261121-22.md) ｜ 相关坑：P-072/P-073/P-074/P-075

**在途二：~~T-078 M2 安装器编排~~ 已由 T-083 应用内安装向导替代（2026-11-30 结算，不再做）**
- iss 注释「本安装器不联网，桌面端改由 GoodyBox 应用内安装向导按需下载静默装」落字；悬浮球新形态用户另议；细档 [handover/t078_dsh_desktop_migration.md](handover/t078_dsh_desktop_migration.md)

**待开工：Phase 3 dsh bundle 化（动工条件未齐：P1/P2 代码已落地 ✅ + core 真机稳定一周（未满）+ 用户批准（未批））**
- P3-1 PoC 先行（activity_daily 单工具）；计划：[docs/design/20261130-architecture-refactor-plan.md](../design/20261130-architecture-refactor-plan.md) §Phase 3。Phase 2 已随 T-085 落地（dd4f816），用户侧下次 GoodyBox 启动会看到：日报任务 prompt 自动原位升级 v2 + AGENTS.md 托管基线刷新（均无需操作）

**/optimize 遗留（T-082+T-123）**：运行 #1~#4 台账、待用户决策 16 项（#1/#2 的 11 项+#3 的 2 项+#4 新 3 项）与后置批（覆盖率工具 OpenCppCoverage 待授权安装、domain_tests 拆分、F1 主链线程池化、UI 纯逻辑抽测等）见 [docs/optimization/ledger.md](../optimization/ledger.md)；运行 #4 真机验证清单见当前任务 T-123 块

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
- **原因**：管道链的退出码只反映最后一段（tail）；MSBuild 的 LNK1104 错误行混在长输出里未被检查，exe 时间戳未复核。
- **解决**：构建输出重定向到文件再查退出码与错误行，或 `PIPESTATUS`；构建前先 `--quit` 体面退出（P-075 同型锁）。教训：管道链的 `$?` 只代表最后一段，关键命令的退出码必须显式取。

### P-105 GoodyBox 静默退出 + Explorer 外壳崩溃（根因未定，观测中）
- **关联任务**：T-108 观察期 ｜ 记录智能体：Agent_20261202122000
- **现象**：22:26 Explorer 崩溃重启（BEX64/ntdll c0000409，WER 实锤）；GoodyBox 进程消失但零痕迹（无转储/WER/事件记录/crash 目录）——有序退出或静默崩溃不可辨。用户未见任何弹窗。
- **原因**：未定。候选：①日历钩子 DLL 与外壳互为因果（P-080 家族：宿主先死→钩子孤儿→数分钟后 explorer 崩）；②外壳先崩→GoodyBox 表面宿主/托盘链失效退出。当晚 21:5x-22:1x 曾删 tools/dsh+tools/node（M3 直接退清尾），时序相邻但 M3 二进制无 tools 依赖，因果存疑。
- **解决**：退出路径可观测化（main 事件循环退出 rc 留痕+MainWindow 反装配开始留痕→qt 日志）——下次再发生即可辨「有序退出 vs 崩溃/强杀」；教训：宿主进程自身退出无痕迹是长驻应用的观测盲区，退出路径要有行车记录仪。
- **二次实锤（12-05 22:10，运行 #5 取证）**：explorer 再崩（事件日志 Application Error，ntdll c0000409）前后 GoodyBox 31836 静默消失——qt 日志 mtime 停在其启动时刻（无「事件循环退出」行=非有序退出）、crash 目录零转储，与首例形态一致；候修 T-081（钩子 DLL 孤儿态根修）仍是候选根治。实例已重新拉起（28224）。
- **三次实锤（12-09 18:48，用户报「卡死」）**：事件日志一秒内 ZCode 挂起（1002）→ explorer 崩（1000，ntdll c0000409 同签名）；GoodyBox 17232（**T-132 exe**，已运行约 40 分钟、同步已跑）静默消失，同窗 Java 同步服务同亡（node 侧车孤儿残留）——与 T-132 同步代码无因果证据（签名与 P-105 一致、ZCode 无关同步），T-081 根修升级为优先候修。实例已重新拉起（36912）+ Java 服务重启。

### P-113 提案 JSON 定位键与自身 id 同键覆盖
- **关联任务**：T-122 ｜ 记录智能体：Agent_20261203163000（T-122 会话发现，运行 #4 补编号）
- **现象**：提案条目以「被改待办的 id」同时充当提案自身标识与定位键，同键互相覆盖。
- **原因**：单键承担双语义。
- **解决**：提案自身标识分名 target_id。教训：一个 JSON 键只承担一个语义，复用即覆盖。

### P-114 提案目录未挂 dataRoot 致测试隔离失效
- **关联任务**：T-122 ｜ 记录智能体：Agent_20261203163000（T-122 会话发现，运行 #4 补编号）
- **现象**：提案文件路径最初挂家目录，单测与生产实例读写同一目录互相污染。
- **原因**：新持久化面未走 dataRoot 出口。
- **解决**：提案目录挂 Paths::dataRoot()/todo-proposals/。教训：新增持久化一律走 dataRoot 出口，测试隔离随之免费。

### P-115 lambda 体内禁用 QVERIFY（断言被吞假绿）
- **关联任务**：T-122 ｜ 记录智能体：Agent_20261203163000（T-122 会话发现，运行 #4 补编号）
- **现象**：lambda 内 QVERIFY 失败不判测试失败，用例假绿。
- **原因**：QVERIFY 宏以 return 展开到所在函数，lambda 为 void 返回上下文，断言被静默吞掉。
- **解决**：lambda 内改用比较宏（QCOMPARE/QVERIFY2 可判失败形态）或拆出独立测试函数。教训：QVERIFY 只能用于测试函数体本身。

### P-116 C 机全新重建漏装 zxing——二维码识别静默编译为不可用，v0.6.1 安装包随之缺失
- **关联任务**：T-094 / T-124 ｜ 记录智能体：Agent_20261204234500
- **现象**：C 机 12-01 起（T-094 全新重建）每次配置都打一行 `QR: tools/zxing 不存在，二维码识别编译为不可用`，构建照常成功；ctest `qr_scan_fixture` 槽为 SKIP；12-03 在该树上打出的 v0.6.1 安装包按推断不含二维码识别（未拆包验证；用户裁决暂不重出包）。
- **原因**：新机依赖安装只跑了 install_qt/install_rapidocr，漏了 install_zxing，且当时未跑 ctest；可选依赖缺失时 CMake 只提示不报错，无人读配置期输出。
- **解决**：12-05 补跑 `scripts/install_zxing.py` 并显式重跑配置后重建（ctest 119 无跳过）。教训：**可选依赖的配置期提示不是噪音；补装 `tools/` 下依赖后必须显式 `cmake -S . -B build`（新目录出现不触发自动重配）；新机重建后对照依赖清单核验并跑一遍 ctest。**

### P-117 MCP 九模块的 windeployqt 与 D3D 三件剔除相互干扰（并发争抢 / 串行放回）——已修（T-125）
- **关联任务**：T-120 / T-124 ｜ 记录智能体：Agent_20261204234500
- **现象**：①`cmake --build --parallel` 下偶发 MSB3073（`Cannot copy dxcompiler.dll ... Cannot create`），九个模块的 POST_BUILD windeployqt 同时往同一输出目录部署；②按文档命令串行全量重链后，`dxcompiler.dll`/`dxil.dll`/`D3Dcompiler_47.dll`（约 20MB）留在 build/Release，打安装包会被带进去。
- **原因**：T-120 起每个 `goodybox_mcp_<模块>` 各带一次 windeployqt，与 GoodyBox 的「部署后删 D3D 三件」共享目录：并发时争抢创建同一文件；串行时模块步骤排在剔除之后，发现缺失又放回。
- **解决**：①按文档命令串行重跑即可（后台构建的退出码取显式回传的 BUILD_EXIT，任务通知里的 exit code 是末尾 echo 的）；②残留用 `cmake -E rm -f` 三件清除（C 机 12-05 已清）；**根治待用户裁决**：模块的 windeployqt 跳过 D3D 编译器部署，或把剔除挪到统一收尾步骤。教训：同一输出目录上的多个部署型 POST_BUILD 不能并发；「先部署后剔除」在后面还有部署步骤时不成立。
- **T-125 根修（12-05）**：模块的 windeployqt 加 `--no-system-d3d-compiler --no-system-dxc-compiler`，不再部署 D3D 三件；串行全量重链实证残留为零。`--parallel` 勿用的口径不变（全新构建目录下 Qt 运行库仍可能并发争抢）。

### P-118 Qt 多参 arg() 按占位符名次取参——模板删占位符不删参数，设置页配色自 4cba793 起错位——已修（T-125）
- **关联任务**：T-120 批二 / T-124 ｜ 记录智能体：Agent_20261204234500
- **现象**：运行日志出现两条 `QString::arg: 2 argument(s) missing`；按映射推得（未目验）：设置页卡片组背景取到强调色、说明文字 `#settingCardDesc` 取到悬停底色 `#313131`（应为 `#CBCBCB`）近乎不可见；代办面板「全天」按钮选中色取到主文字色而非暖强调色（11-30 起的旧问题）。
- **原因**：Qt 6.8 `argToQStringImpl` 把模板中出现的占位符编号排序去重后按名次取参（Qt 源码 qstring.cpp 核实）。`SettingsDialog::applyTheme` 在 T-120 批二删掉 `%5`/`%10` 用法但仍传 10 个参数，`%6` 起整体前移一位；`CalendarTodoPanel.cpp:265` 模板只有 `%1`/`%4` 却传 4 个参数。
- **解决**：待修（见候修）。修法：前者去掉多余的 `t.accentSoft`、`t.accent` 两个实参使 8 参对 8 位；后者改 `.arg(darkQss, overlay::warmAccent().name())`。教训：**多参 `arg()` 的实参个数必须等于模板占位符个数；改模板时同步改实参，出现 `argument(s) missing` 警告即配色已错位。**
- **T-125 根修（12-05）**：两处模板改为占位符连续编号且与实参个数相等；重链后运行日志不再出现 `QToolButton` 那条警告（启动路径实证），设置页那条须打开设置对话框才触发，静态核对为 `%1`~`%8` 对 8 个实参，目验待用户。
- **运行 #5 复核（12-05）**：src/ 全树 50 处多参 arg() 独立扫描，46 处简单形态+4 处链式/重载形态逐一核验无误，无 P-118 级残留（探查报告 §2b）。

### P-119 排空循环重入——同一定时条目被重复执行 2~4 遍，白烧约四成 token
- **关联任务**：T-127（架构取证发现；根修待批 1）｜ 记录智能体：Agent_20261206014000
- **现象**：12-05 的 45 个定时条目跑了 85 次 run（22 条跑了 2~4 遍），重复部分 316 万 token；规律是每小时第一个任务跑 1 次、第二个紧跟着跑多遍。`inbox.ts` 注释里的「月报 4 连跑」同病。
- **原因**：`main.ts` `processQueue` 三个入口（入箱回调/30s 拍/冷恢复）可并发；`takeNextPending()` 取件不认领，条目要到 `runWakeItem` 开跑才转 running，窗口期内被另一个循环重复取走。dedupKey 只挡住了重复入箱。
- **解决**：待修（T-127 批 1 第 1-1 条）——取即认领 + 排空循环单飞。教训：**队列取件必须原子认领；可重入的排空循环要在让出事件循环之前把件标走。**

### P-120 压缩判据读整轮累计 + 保留地板留大结果——频繁触发却压不下去，且全程不记账
- **关联任务**：T-127（架构取证发现；根修待批 1）｜ 记录智能体：Agent_20261206014000
- **现象**：12-05 压缩 52 次（每小时 2~3 次）；压缩后/压缩前体积比最高 0.95（15.6 万字符压完还剩 13.8 万）；压缩轮用量本地无任何记录，平台账单约两到三成对不上账。
- **原因**：`shouldCompact` 读的是 run 内各轮 promptTokens 之和，2~3 轮的 run 在三分之一线就触发；`RETAIN_FLOOR=4` 把最新的大工具结果留在基线；落盘轮不带 system 前缀（缓存全未命中）且最多 4 轮。
- **解决**：待修（T-127 批 1 第 1-5 条 + 批 3 记账）——改读末轮真实用量、落盘轮限 1 轮并带 system 前缀、加序列化上限。教训：**触发线要读「当前真实占用」而非「累计流量」；保留地板不能把最占地方的条目留下来。**

### P-121 activity_daily 只返回每流前 200 行——过了 200 行的新活动永远读不到
- **关联任务**：T-127（架构取证发现；根修待批 2）｜ 记录智能体：Agent_20261206014000
- **现象**：管家在 MEMORY.md 里自造「哨兵时间戳」判新增；12-05 的 timeline 流 19:00 后就读不到，只能靠别的流硬凑；全天五流原文（单条最大 11.5 万字符）无闸门直接进会话历史。
- **原因**：`runActivityDaily` 从文件头读到 max_lines 即停（单行上限 2000 字符、五流各 200 行），没有时间窗也没有尾部语义。
- **解决**：待修（T-127 批 2 第 2-4 条）——加 `since` 时间窗 + 尾部语义 + 收紧上限。教训：**增量型任务的数据源必须支持「自某时刻起的最近 N 条」，头部截断对它等于失明。**

### P-122 API Key 解析序环境变量优先——网页改的 key 侧车一重启就被 INI 旧值盖回（候修，按代码推演未实测）
- **关联任务**：T-127（架构取证时发现）｜ 记录智能体：Agent_20261206014000
- **现象**：推演结论（未实测）：在网页「智能体设置」改 key 当下生效，侧车重启后回到 `GoodyBox.ini` 的 translate/apiKey。
- **原因**：`GahModule.cpp` 拉起侧车时把 INI 的 translate/apiKey 注入环境变量；`gah/src/main.ts` 的 key 解析序是「环境变量 → config.json」，与 T-120「config.json 为唯一真源」口径相反。
- **解决**：候修（T-127 批 5f：解析序对调，config.json 优先、环境变量兜底）。当下换 key 的正确入口是原生设置页的翻译 API Key（联动会同步写 config.json 并热重启侧车）。教训：**声明了唯一真源，就要让所有读取路径都以它为先。**

### P-123 Git Bash 调 ISCC `/D` 开关被 MSYS 路径转换吞掉
- **关联任务**：T-128 ｜ 记录智能体：Agent_20261208135508
- **现象**：Git Bash 直接调 `ISCC.exe /DMyAppVersion=9.9.9-test packaging/GoodyBox.iss` 报「You may not specify more than one script filename」，/D 开关被改写。
- **原因**：MSYS 对以 `/` 开头的参数做 POSIX→Windows 路径转换，拆散了 ISCC 的开关。
- **解决**：前缀 `MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*'` 调用。教训：给原生 exe 传 `/X` 形态开关先想 MSYS 路径转换；同族——MSYS grep 行尾匹配会假读数，行尾取证一律字节法。

### P-124 QHash 迭代序进程随机——按位对应的测试断言假绿假红
- **关联任务**：T-130 ｜ 记录智能体：Agent_20261209150500
- **现象**：sync_push_batch_and_commit 用例 ctest 全绿、直跑同一 exe 却挂 commitPushResults 断言，两次运行结果不一致。
- **原因**：Qt 5.15+ QHash 每进程随机化种子，遍历序不定；推送批内条目顺序随 QHash 迭代序，测试给 applied 标志按假想顺序硬编码 {true,true,false}，落错的条目上。
- **解决**：标志按 uuid 生成不按位置硬编码；连跑三次确认稳定。教训：与「容器迭代序」按位耦合的断言必须按内容寻址，ctest 绿≠无顺序耦合，直跑复验是最低配置。

### P-125 前置声明放全局作用域——/permissive- 下定义处签名失配 C2511
- **关联任务**：T-132 ｜ 记录智能体：Agent_20261209150500
- **现象**：SyncAccountDialogs.h 在全局作用域 `class AppServices;` 前置声明；编译报 C2511 构造器签名不匹配（成员能解析、构造器不能），最小 TU 复现稳定。
- **原因**：真类是 goodybox::AppServices；cpp 后续 include 的头声明了命名空间内版本——/permissive- 严格查找下，定义处（命名空间内）的 `AppServices` 解析到 goodybox::AppServices，与声明处（全局前向）类型不同 → 签名失配。
- **解决**：前置声明挪进 namespace goodybox。教训：**前置声明必须与真类同作用域**；排查手法=最小 TU + /permissive- 开关 A/B 复现，再以 /P 预处理核对编译器实见的类形态。

> 更早热坑：P-089~P-099 → [handover/archive/pits-089-099.md](handover/archive/pits-089-099.md)
> 更早热坑：P-083/P-084/P-088 → [handover/archive/pits-083-088.md](handover/archive/pits-083-088.md)
> 更早热坑：P-072~P-082 → [handover/archive/pits-072-082.md](handover/archive/pits-072-082.md)

> 冷坑索引：P-001~P-020、P-024、P-026~P-027 → [handover/archive/pits-001-028.md](handover/archive/pits-001-028.md) ｜ P-008、P-021~P-023、P-025、P-029、P-031~P-035、P-038、P-039、P-046 → [handover/archive/pits-008-046.md](handover/archive/pits-008-046.md) ｜ P-054~P-061 → [handover/archive/pits-054-061.md](handover/archive/pits-054-061.md) ｜ P-062~P-071 → [handover/archive/pits-062-071.md](handover/archive/pits-062-071.md) ｜ P-101~P-104 → [handover/archive/pits-101-104.md](handover/archive/pits-101-104.md）

## 修改台账

> 维护智能体：Agent_20261117004800

> 更早台账（2026-11-01 ~ 12-03）→ [handover/archive/ledger-arch.md](handover/archive/ledger-arch.md)

| 时间 | 智能体 | 板块 | 操作 | 摘要 |
|---|---|---|---|---|
| 2026-12-09 18:5x | Agent_20261209150500 | 本机(18:48 explorer 崩 c0000409+ZCode 挂起+GoodyBox/Java 同亡=P-105 三次实锤→GoodyBox 36912+Java 18080 重启恢复) / git(三仓推送：desktop 9158fce..152a6db、server 5127e40 首推、mobile de9daac 首推，均经代理 17890) / handover(P-105 三次实锤行/台账) | 用户报「卡死」→事件日志定位 P-105 家族第三次实锤（候修 T-081 升优先）；恢复双端后完成用户令「提交+开仓指引+推送」 | 三仓上库：desktop origin/master=152a6db、server=goodybox-sync-server(新私仓)、mobile=goodybox-mobile(新私仓)；18:48 事件细节见 P-105 三次实锤行 |
| 2026-12-09 18:1x | Agent_20261209150500 | core(sync 引擎两段式重写) / app(SyncModule 长轮询+两段式对账+改密槽/SyncClient wait·changePassword/AppServices 改密槽) / ui(三弹窗 SyncAccountDialogs+同步页重做) / tests(同步用例改写+四策略专项) / CMake(ui_settings 加文件) / server(全仓 Java 迁移+protocol v1.1+deploy 重写，提交 5127e40) / 本机(生产重链 0 警 exe 18:01+Java/MySQL 服务常驻 18080) / handover(头部/历史 T-132/当前任务/坑 P-125/台账剪切 ledger-arch) | 用户四点批注（同步策略/推送/登录拆弹窗+登录态/数据库分层）→ Java 21 迁移+两段式对账+长轮询+三弹窗全落地；Java 34 绿+桌面 146 绿+真机复验（重注册 18 条重上云，长轮询实测服务端→桌面 1.9s，墓碑传播无残留） | C2511 坑=P-125（前置声明作用域）；探测条目已墓碑清理；两仓桌面树未提交待令；server 已提交未推送 |
| 2026-12-09 17:0x | Agent_20261209150500 | 本机(服务端拉起 18080 常驻 data\+生产优雅退出 19204→串行重链 0 警 exe 16:46>源码→拉起 9700) / temp_scripts(pywinauto 验收脚本+托盘三坑修复) / handover(头部/历史 T-131 验收行/台账) / .venv(pywinauto 安装) | 用户令「真机验收，拉起服务端桌面端试注册登录」+用户手动完成同步：注册 Xiaopenggu→18 条真实待办上云，cursor=18/pending=0 与服务端互证，请求链全 200 | 真机验收通过；pywinauto 托盘自动化未走完（三坑已修备查）；服务端在跑、桌面同步开 |
| 2026-12-09 16:4x | Agent_20261209150500 | server(package/tsconfig/src 七域/test 六文件/scripts 两件/docs deploy.md+protocol 回改+README 重写) / temp_scripts(冒烟脚本) / handover(头部/历史 T-131/当前任务/台账) | 用户令「Windows 上模拟服务端，接口一个个写好测试」：服务端 MVP 本地落地，vitest 41 全绿+tsc 干净+真实例冒烟 13 项全过（桌面线上格式互通实证）；protocol.md 回改 rev/404/413/logout | M1 收官只剩 CVM 上机；两仓产物均未提交待令；测试中途根修：业务错误缺 expose 不达 4xx/限体 destroy 致 RST 改有界丢弃/SQLite changes() 计匹配行 |
| 2026-12-09 15:3x | Agent_20261209150500 | server\docs(protocol.md v1 落盘) / core(sync 三件套+Paths::syncDir+Settings 同步键组) / app(AppServices 八槽+SyncModule/SyncClient 新模块+CalendarModule 发布两槽+MainWindow 注册) / ui(CalendarPanel 两槽+SettingsDialog「同步」页导航 8→9) / tests(同步域五用例) / CMake(core/app/tests 三处) / README(功能表+目录树+设置表三行) / handover(头部/快照/历史 T-130/当前任务/坑 P-124/台账) | 用户令「先开发服务端和桌面端，服务端先搁置」：桌面 M2 全链落地（服务端只落协议文档零代码），ctest 137→142 全绿三连跑、0 代码警告 | build-check 旁路验证，生产 exe 未重链；真机对拍待 M1 服务端；两仓产物均未提交待令 |
| 2026-12-09 14:5x | Agent_20261209144750 | requirements(需求单+需求书落盘+§4/§13 布局决议) / 父目录(整仓搬 desktop\+mobile\server\ 骨架仓 git init) / 本机(优雅退出 31832+侧车 10632→ini 保全→build 双树清→重配重链 0 警→ini 回填→拉起 19204+侧车 33284) / handover(头部/快照布局与生产行/历史 T-129/当前任务新块+T-128 重链项结清/台账) / _migrate_backup(迁移脚本+ini 备份) | 用户令「大目录分成三个小目录」：父目录式三仓落地（T-129）；三端同步需求书同步成稿 | git 树零改动无提交；_migrate_backup 留 ini 备份与迁移脚本（运行确认后可删）；ctest 未重跑（同源提交 12-08 已验 137 绿） |
| 2026-12-08 18:1x | Agent_20261208135508 | git(合并推入) / 头部 / 快照(当前状态) / 历史(T-128) / 当前任务(T-128 块) / 踩坑(P-123) / 台账 / ledger(运行 #6 节+编号让位) / 代码(T-124→T-128 注释改号) / temp_scripts(合并解算+回植脚本) | 并行线合并：merge origin/master（T-125~T-127）+本地 T-124 改号 T-128/P-116→P-123/运行 #5→#6；冲突 7 文件手解（docs 取远端基底回植/loop.ts 两线并集/测试双方保留）；合并树 vitest 238/ctest 137/0 警全绿 | 单笔合并提交后推送；推送后口径另记 |
| 2026-12-04 22:4x | Agent_20261204200000 | 头部 / 快照(当前状态) / 当前任务(T-123 块) / 台账 / ledger(运行后记) | 用户令「推送」：单笔 d4ba4ca 提交运行 #4 全部改动（57 文件）+基线 4cba793 推上 origin/master（82d88b7..d4ba4ca）；文档口径随改 | 工作区干净；生产重链与侧车重启待办不变 |
| 2026-12-04 23:3x | Agent_20261204200000 | 当前任务(T-123 生效口径) / 本机(生产重链 exe 23:31+拉起 18428+侧车 36592) / ledger(运行后记) | 用户托盘退出后生产重链：0 代码警告、exe 23:31>提交 23:27（P-103 口径）、mcp_todo 等 9 模块 exe 同批重链；拉起后侧车随启=TS 改动生效 | 运行 #4 全部改动生产生效；待用户真机验证清单不变 |
| 2026-12-04 21:0x | Agent_20261203163000 | 头部 / 历史(T-122) / 当前任务(T-122 块) / 台账 / core(CalendarTaskItem.ai+TodoScheduler 过滤+TodoProposal 新协议) / mcpserver(四改类工具提案制+reason 必填+ai 输出) / ui(渲染/面板/搜索滤 ai+TodoProposalDialog) / app(watcher 新信号+MainWindow 防抖弹窗) / app(AgentInboxModule kTodoPrompt 重写) / tests(todo 两用例重写+新用例) / requirements(需求单) / 本机(双树重链重启) | 用户需求+三批注：AI 待办带标记用户不可见；增删改弹窗裁决（ZCode 提问式逐条含原因：认可/保留/其他提示回注）；prompt 去倾向+防幻觉复核+判断用户完成（用户待办不删只提案）；批三侧栏两修同批 | 双树 0 警；ctest 117 全绿；生产重链重启；真实弹窗待整点触发验收 |
| 2026-12-04 19:4x | Agent_20261203163000 | 历史(T-121) / 踩坑(P-112) / 台账 / 细档(t121 诊断) | 用户问「待办管理为什么从没写过」：四源取证（wake.jsonl 51 任务/gah.db events/tasks.json/ini 开关）——①26 次模型调用失败（12-03 基线 400+12-04 401 key 发散）②成功 25 次全为只读判定（todo_add 全库调用=0）③12-03「新增 3 条」系幻觉完成（P-112，当时台账被误导） | 纯诊断零代码改动；候选动作（清 9 条过期档/放宽宁少勿滥/防幻觉校验）待用户裁决 |
| 2026-12-04 19:1x | Agent_20261203163000 | 细档(t120 §9 批三) / gah/web(.eti-bar z-index:2 压 hover 灰底 / 侧栏差异化 margin：组内 gap 1px、组间 16px) / 本机(测试侧车清场误杀生产侧车——看门狗补拉实证) | 用户复验两连：①悬停灰底盖住蓝条（条在 DOM 前列被后绘制项背景压住）→ z-index 提层；②分组间距无层级 → 组内紧凑/组间拉开的差异化 margin | 浏览器实证：MCP 项 hover 灰底+蓝条共存；截图底部重复文字经 DOM 探查证实为 IAB 截图合成残影（页面无此元素，勿据截图改 DOM）；纯 web 改动刷新即生效 |
| 2026-12-04 18:3x | Agent_20261203163000 | 细档(t120 §8/§9) / ui(SettingsDialog QSS 选中唯一化+ElasticNavIndicator 收编 fluent::) / gah/web(Fluent 暗色 token 对齐+交叉淡出 retireView+ETI 联动色) / 本机(重链重启 4444+测试侧车清场) | 用户三连反馈批二：①原生设置双高亮根修（QSS selected 行底+静态左条退役，弹性条唯一指示）②网页「消失再出现」根修（取证排除条本身——轨迹连续；真凶=旧页瞬隐+新页透明淡入空窗，改交叉淡出叠层驻留 160ms）③网页风格对齐软件设置（:root 整组换 Fluent dark token+硬编码色全量替换+Segoe UI Variable）④复用收口（减少动态探测调 fluent:: 单一出处） | 浏览器复验：Fluent 配色截图+蓝条唯一高亮+交叉淡出采样（80ms 旧页 0.28 驻留新页同屏）；build 0 代码警告 ctest 116 绿；生产重链重启 |
| 2026-12-04 17:4x | Agent_20261203163000 | 头部 / 快照(五处 T-120 口径) / 历史(T-120) / 当前任务(T-120 块+六块 12-02 老验证块归档 current-superseded-1202) / 踩坑(P-111) / 台账 / mcpserver(九模块拆分+McpModules+改名别名) / app(GahModule 迁移+GAH_MCP_DIR+gahOpenView / SettingsDialog 跳转卡+ElasticNavIndicator / Settings config 优先 / AppServices 槽) / gah(config v2+McpHub+provider 热更新+新端点+web 侧边栏/ETI/智能体页/MCP 页) / tests(domain_tests 模块组+mcp/gateway 用例) / requirements(需求单) / 本机(双树重链+旧 server exe 删+重启恢复) | 用户五项裁决+弹性侧划线追加：网页三分区侧边栏/智能体设置全量上网页（config.json 唯一真源热生效）/MCP 真拆 9 模块 exe/打开文件夹根修/双端弹性侧划线；T-119 的 INI→config 联动退役 | vitest 106 绿+typecheck 干净；双树 0 代码警告 ctest 116 绿；浏览器 E2E 全过（弹性条几何/热操作端到端）；主档 455/500 |
| 2026-12-04 15:5x | Agent_20261203163000 | 历史(T-119 追加去抖) / app(GahModule m_cfgSyncDebounce 3s) / 本机(重链重启 2104——--quit 净退二次实证) / git(一笔) | 用户批注确认「修改即保存」语义（即时保存 2026-11-19 起即设计）——顺手修逐字输入连发热重启的抖动隐患（3s 去抖合并） | 重链重启 2104；config.json 保持 glm |
| 2026-12-04 15:2x | Agent_20261203163000 | 历史(T-119) / app(GahModule settingsChanged 联动重写 config.json provider+hotRestartSidecar) / 本机(重链重启 12056+侧车 28656) | 用户四条验收反馈：GLM 401 根修（智能体页从没写过 GAH config.json，ini 直测成功掩盖发散——联动重写+热重启，生产收敛 glm）/设置非模态（exec 挡应用级窗口与截图 overlay 两案同根）/监控卡顿红线检查合规+探针取证方案（909ms 泵停摆实证，需监控开启复现归因） | 16:00 整点任务为 GLM 修复验证点；测试连接成功≠GAH 侧生效（ini 直测 vs env+config） |
| 2026-12-04 11:2x | Agent_20261203163000 | 历史任务(T-118) / 头部 / 台账 / ui(CalendarTodoPanel m_descScroll+wheel 分流+绘制平移) / git(一笔) / 本机(重链重启 34592) | 用户报代办卡片简介超 4 行滚不到底：展开简介块内滚动在 T-100 编辑下沉重构时丢失（wheelEvent 只滚列表+圆角裁剪裁掉超出）——补按条目键的块内偏移（wheel 落简介视口且超高即驱动偏移，mutateItems 重置） | build-check 0 警 ctest 绿；生产重链；待用户双击格子实测滚轮 |
| 2026-12-04 11:3x | Agent_20261203163000 | 历史(T-118 追加) / ui(简介视口 IntersectClip) / app(GahModule m_shuttingDown 闸+main 双实例弹窗后置) / 本机(重链重启 19136——--quit 一次净退=闸生效实证) / git(一笔) | 用户截图报简介与标题文字重叠——偏移上移需视口相交裁剪；重链时 --quit 卡死取证=反装配中补拉竞态（waitForFinished 派发点复活侧车）+双实例弹窗 qFatal，两处小修 | 生产重链（exe 11:30>源码 11:29）；卡死实例未强杀自解，强杀路径未动用 |
