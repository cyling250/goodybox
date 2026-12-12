# 项目交接文档

> 本文档由 AI 维护，用于任务交接。主档 ≤ 500 行，旧条目见 docs/handover/archive/（按编号按需检索，不通读）。
> 最后更新：2026-12-12 13:4x（**T-143 本机父目录重建+三仓就位+SDK 补齐+三端构建拉起**——desktop 搬入 E:\GoodyBox、server/mobile 克隆、Gradle 8.10.2+Maven 代理修正、server 63 测绿+jar 42MB 拉 18080（e2e 注册 200）、mobile apk 12.5MB 上模拟器登录页渲染、desktop 全量重链 GoodyBox.exe 拉起） · Agent_20261212125300







## 项目快照

> 维护智能体：Agent_20261116165900

- **项目名称**：GoodyBox（T-086 定名；前身线：MySnipaste → Snipaste → GoodyBox；T-101 全库与数据身份统一洗名）
- **一句话描述**：Windows 全局实用小工具箱（常驻托盘、热键唤起、功能模块可拔插）——当前内置区域截图 + 本地离线 OCR（RapidOCR）+ 大模型翻译（OpenAI 兼容 / Anthropic 双协议）+ 贴图 + 活动监控（键入/时间线/OCR 快照本地日志）+ GAH 自研智能体管家（T-108：always-on 侧车 + 侧边栏网页（T-120 三分区）+ MCP 九模块 31 件域工具）+ 桌面日历与代办提醒（T-054/T-088，照搬 E:\rlqd 注入机制）+ 收纳盒（桌面图标整理）+ 全盘文件秒搜（T-093，Everything 式 Alt+Q），持续新增小工具
- **仓库布局（T-129 起父目录式；T-143 本机重建）**：每机一个父目录（非 git 仓）下辖三仓；**本机 C 机父目录 `E:\GoodyBox`**（2026-12-12 重建：整仓搬入 desktop\，原 F:\GoodyBox 随 F 盘撤销）——`desktop\`（本仓，cyling250/goodybox）、`mobile\`（cyling250/goodybox-mobile，Kotlin+Compose，M3 一期已落码）、`server\`（cyling250/goodybox-sync-server，Java 21+Spring Boot 3.3.4+MyBatis-Plus，自 Node 版迁移，mvn test 63 绿）；三端同步需求书 [requirements/20261209-todo-cloud-sync-prd.md](../requirements/20261209-todo-cloud-sync-prd.md)（§13 决议记录）
- **开源协议**：GPL-3.0（2026-09-02 由 Apache-2.0 变更；衍生作品必须同协议开源，闭源商用不被允许）
- **当前版本**：0.7.0（2026-12-11 发版：tag v0.7.0 + Release 线上 release_id 478208807，资产 GoodyBox-Setup-0.7.0-20261211_2110.exe 49,630,953B；门禁 vitest 238 绿/tsc 净/域测 149 绿，perf 257ms·972MB 无劣化）。版本号在**两处**需同步改：`CMakeLists.txt` 的 `project(... VERSION ...)`（经编译定义 `GOODYBOX_VERSION` 供托盘「关于」与更新检查取用）与 `packaging/GoodyBox.iss` 的 `#define MyAppVersion`。**私有仓更新凭据已内建（T-142）**：ini `update/githubToken`（通用页「GitHub 更新令牌」卡可改，本机已落 git 存凭据）；无 token=匿名仅公开仓可用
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
  - `src/ui/` — 界面层按功能分库：`goodybox_ui_theming`（T-069 Fluent token 底座：FluentTokens/fluentTheme **四方向×明暗八套**（T-136，2026-12-10：paper/pine/gilt/dusk 方向真源=CalendarSettings.appearanceTheme，方向缓存经 setFluentPaletteDirection 同步）+通用 QSS 生成器（含 fluentMenuQss 菜单基线）+applyFluentWindowChrome，**全部 UI 配色唯一来源**，新窗口接法见 FluentTheme.h 头注释）/ `goodybox_ui_capture`（截图画布+工具栏+OCR 面板）/ `goodybox_ui_pin`（贴图窗口）/ `goodybox_ui_translate`（划词翻译卡片）/ `goodybox_ui_settings`（设置对话框：T-069 起左导航+SettingCard 分组卡片+ToggleSwitch，即时生效），`goodybox_ui_calendar`（桌面日历：共享内存画布/渲染器/宿主控制器/**代办面板 CalendarTodoPanel + 提醒弹窗 TodoAlertDialog**，T-054/T-088）/ `goodybox_ui_box`（收纳盒：BoxPanel/渲染器/调整覆盖层）/ `goodybox_ui_search`（T-093 全盘秒搜：Spotlight 迷你搜索框 SearchWindow，引擎在 core/search）/ `goodybox_ui_shared`（DesktopSurfaceHost 贴壁纸表面宿主等；DesktopStack Z 序协调器已随球退役），聚合为 INTERFACE 目标 `goodybox_ui`
  - `src/mcpserver/` — GoodyBox MCP 能力桥（T-074 建，**T-120 域拆分**）：9 个模块 stdio server exe `goodybox_mcp_<模块>`（calendar日历5/todo代办5/activity活动3/box收纳盒3/translate翻译1/system系统3/capture截图识别4/search秒搜1/digest摘要6，共 31 件，前缀钉 `goodybox_*`，见移交备忘⑦；改名 5 件走 mcpNormalizeToolName 别名兼容）；工具本体在 `goodybox_mcpserver` 静态库（McpTools 纯函数 + McpToolsDomain 单表注册表 + McpModules 模块目录与公共泵，归属按名前缀派生），薄入口 module_main.cpp 经 GOODYBOX_MCP_MODULE 宏注入模块 id；由 GAH McpHub 经 stdio 按模块拉起
  - `src/hook/` — 桌面日历 Explorer 注入 DLL 源码 `calendar_hook.cpp`（纯 Win32，CMake 目标 `goodybox_calendar_hook` → `GoodyBoxCalendarHook.dll` 与 exe 同目录，T-054）
  - `tests/` — QtTest 域逻辑单元测试（ctest 运行，`GOODYBOX_BUILD_TESTS` 默认 ON；149 用例（QtTest Totals，含 2 自动槽；T-136 后口径：+四方向主题与 Fluent 方向三用例））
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
- **当前状态**：远程 = `cyling250/goodybox`（master 已推至 **d674229**（12-11 用户两令推：0c42c1b=T-138/139/140+账号卡登录态分派+登录弹窗修复、d674229=v0.7.0 版本 bump+perf 脚本修复；其下 fe9fbec/7a9af2e=T-136/T-137、46dd289=同步账号弹窗互切、23fc9bf=T-081b、6555e79=T-134），其下 7ade407=真机观察入档 / 2f7fce4=批 4 做梦 v1 / d9e21a9=批 3 记账熔断 / c991d50=批 2 C++ 两件套 / 37e5a9a=批 1 TS 止血 / 0b8073f=蓝图文档 / 0cd4174+49c9120=T-126 运行 #5；2026-12-07 用户令「推送」一次性上库；**v0.7.0 正式 Release 已线上（2026-12-11 经 API 发布：release_id 478208807，资产 GoodyBox-Setup-0.7.0-20261211_2110.exe 49,630,953B；仓库 private→匿名 API 404，应用内「检查更新」失效为旧状待用户裁决）**；v0.6.1 旧包 12-03 发布（不含二维码识别，P-116 推断，用户裁决暂不重出）；**架构改造 Phase 1+2 已落地**（T-084/T-085；Phase 3 bundle 化待动工条件）；T-078 M2 安装器编排已由 T-083 应用内安装向导替代；T-104 网页版 DSH→T-108 GAH 全链落地（DSH 退役）；本机生产 = master **d674229** 全量重链（12-11 21:03 v0.7.0 发版重链 0 警；0.7.0 exe 21:2x 拉起，路径 F:\GoodyBox\desktop\build\Release；**原「待托盘退出串行重链」随本次全量重链结清——T-126 批 A/B/C+T-127 批 2+T-128 批 1/4 已全部编入生产**）；验证基线 **vitest 238 绿 / 域测 149 绿 / tsc 净**（12-11 v0.7.0 发版门禁；build-check 旁路，0 代码警告）；**T-136~T-140 已落码已重链已上库**（fe9fbec/7a9af2e=T-136/T-137、0c42c1b=T-138~140+账号卡修复，2026-12-11 用户令「提交推送」；色卡原型入库 desktop\原型\色卡\）；无 CI；OCR/zxing 引擎缺失时不阻断构建（运行时提示不可用/二维码不可用）；诊断探针已门控（`GOODYBOX_PROBE=1` 才装配）；**C 机生产实例 28224 在跑（宿主 12-05 23:5x 拉起；侧车两度重启 2340→12364→41972，看门狗补拉实证）**；Esc 卡死 bug（用户报修）取证探针就绪待复现（temp_scripts/script_20261205_205800_capture_esc_probe.py）

## 历史任务

### T-147 跨端同步时效修复 + 老终端回线安全性结论（移动端为主）
- **执行智能体**：Agent_20261212125300
- **用户问题**：A「桌面勾选 → 移动端 3-5 分钟才同步，要求 30 秒内」；B「极老终端重新上线会不会打乱既有同步」
- **根因（A，三件套）**：①移动端 `waitLoop`/`reconcile` 只捕 IOException——服务端 4xx/5xx 走 `Network.call` 抛的 ApiException（RuntimeException 系）会**静默杀死长轮询协程**，此后只剩 15 分钟兜底 Worker ②桌面 SyncModule 指纹比对与自身拉取回写/外部写入存在 300ms 竞态，误跳过的编辑滞留至 5 分钟兜底定时器 ③**CLI 通道 dirty 协议整体失效**：CLI 进程无 applicationName，`Paths::dataRoot()`（QStandardPaths）漂到独立目录（goodybox-cli/）且目录不存在时 touchDirty 静默失败——CLI 直写后桌面 reloadSettings 永不触发（另：`todo_edit` 本不支持 done 字段——勾选/取消用 `todo_complete`，实测曾用错工具放大排查）
- **修复**：①mobile：waitLoop 改捕 Exception（退避重挂不死）②mobile：reconcile 增捕 ApiException → lastError 呈现 ③mobile：MainActivity ON_RESUME 即 startWaitLoop+reconcile（打开一秒内新鲜）④desktop：SyncModule 目录事件一律排程对账（撤指纹跳过）+ 推送空批后指纹漂离基线 → 1.5s 补跑 ⑤desktop：dirty 通道统一到 `Paths::dirtyRoot()`（单层 env 固定根 %LOCALAPPDATA%/GoodyBox，双进程共享）——touchDirty 落点与 ExternalSyncWatcher 监听根同改，mkpath 兜底
- **实测（终态）**：桌面 CLI todo_complete（done=false 真差异）16:11:29 → 服务器 rev19 立即落 → **手机后台（FGS、未碰手机）16:11:31.6 对账完成 cursor=19——全程 2.5 秒**；此前手机勾选 → 桌面 6 秒 ✓
- **B 结论（协议层面安全）**：老终端回线不会打乱既有同步——两段式检测（本地无 diff 不推陈货）+ 拉先推后（远端应用即消解陈旧 pending）+ 服务端时钟权威（推送晚于服务器 5 分钟按服务端时间收编）。两个已文档化边界：墓碑仅保留 90 天（>90 天下线终端的本地幽灵条目若被用户主动编辑会在全端复活）；时钟**落后**严重的终端其 pending 可能反复 applied:false 卡住（护栏只治超前，v1.4 可考虑服务端对过去偏移同样收编）
- **后台常驻（用户决议落地）**：新建 `sync/SyncForegroundService`——前台服务持住进程（前台态豁免冻结器/后台清理，长轮询后台真实存活）；specialUse 类型（免 dataSync 的 Android 15 6 小时/日 硬限，subtype 备注用途）；IMPORTANCE_MIN 常驻通知「GoodyBox 同步」；START_STICKY 被杀自愈（onCreate 幂等重挂长轮询）；登录态 start / 登出-401 stop（MainActivity 接线）；权限=POST_NOTIFICATIONS（已有申请）+ FOREGROUND_SERVICE(_SPECIAL_USE)（normal 级自动授）+ 电池白名单（设置页既有按钮引导，荣耀必做）
- **桌面竞态根因（实测日志闭环）**：detect/推送空批与 CLI 写入的 300ms 指纹比对竞态——外部写入落在拉取回写重写的同窗口时被误判「指纹未变」跳过，滞留至 5 分钟兜底定时器 detect 才推（快照届时=最终态）＝用户「3-5 分钟」完整机制；已修（目录事件一律排程对账，指纹仅记账；推送空批后指纹漂离基线 → 1.5s 补跑）
- **相关坑**：日志观测坑——GUI exe 的 qDebug(stderr) 重定向不可靠，桌面同步链路观测需先落文件日志
- **追加一（用户两反馈）**：①**GAH 网页颜色不对**＝中性色族从未随主题（T-139 只注 accent 系，网页底/文本一直 Fluent 冷灰写死，与宣纸墨朱暖纸黑分裂）——修：ui-theme.json 扩展中性色族全量下发（GahModule writeUiThemeFile 加 bg/panel/line/divider/fg/dim/dim2/hover/ctrl/ctrlBorder/subtle/err/ok 等）+ 网关透传（server.ts readUiTheme 白名单扩展）+ 网页注入映射（index.html apply() 中性映射 + 侧划线标签色按注入 fg/dim 实值换算）；实测网页整体暖纸黑与桌面一致（浏览器截图验收）②**自动化任务 LoopError「超过回合上限 16」**＝双重叠加：AI 照 SKILL v1 的 bash 口径示例写命令（$VAR/单引号包 JSON），cmd 下单引号是字面字符+多层转义把 --json 参数弄成非法 JSON → 空转烧满 16 回合——修：SKILL 种子升 v2（cmd 口径正确示例+转义铁律+回合预算提示；带 `<!-- seed-v2 -->` 标记，旧种子自动升级覆盖）+ gah maxTurns 默认 16→**32**（config.ts）；另：`todo_edit` 本不支持 done 字段（勾选/取消走 todo_complete），排查时曾用错工具
- **追加二（用户决议）**：自动化任务页重构+全量启停——①内置两件套（记录归纳/月报探查）加启停开关：builtin-overrides.json 新 `paused` 数组协议（overrides.ts 读写扩展 + AgentInboxModule scheduleTick 过滤：paused 任务到点不入收件表不烧 token，bookmarks 不记，恢复后等下一命中分钟不补跑）②网页 view-sched Apple 卡片化重构（内置两卡：状态徽标「运行中/已暂停」+ 启用 Switch + CRON 行；自定义卡片化：启停/删除/CRON 徽标/提示词预览；暂停态卡片透明度弱化；全部走 T-146 材质 token）③实测：网页开关 → builtin-overrides.json paused 落盘 ✓（桌面 30s 缓存内生效）；**首验抓出 UI 回馈缺失**（切开关后徽标/卡片不重涂，setBuiltinPaused 只写状态行）——修：写成功后 refreshSched 重拉重涂，双向切换徽标即时翻转实测 ✓

### T-146 三端 UI「Apple 风格」重构（布局+动效，主题色零改动；桌面日历模块豁免）
- **执行智能体**：Agent_20261212125300
- **规范（用户四条）**：①节奏 360–550ms、交互微动轻阻尼弹簧/减速 cubic-bezier(0.16,1,0.3,1)，禁僵硬线性与多次弹跳 ②位置/缩放/裁剪遮罩连续过渡，长页粘性分屏与轻视差不阻滚动 ③干净留白+细微纵深，一屏一主角，交互外不抖 ④键盘焦点可见、prefers-reduced-motion 直接终态、无脚本正文可用
- **GAH 网页（gah/web/index.html 单文件内联）**：CSS 动效 token 层（--motion-fast 180/base 360/slow 550 + --ease-decel/spring/standard + reduced 全局时长归零）+ :focus-visible accent 外圈 + 卡片材质（16px 圆角+双色低透投影+留白节奏 20px 内边距/16px 节距）+ 微交互全量 token 化（按钮/开关/导航/输入框 hover+过渡）+ 消息/首屏 rise 入场一次即定 + JS 批（页过渡加 0.985→1 scale 与 reduced 守卫、retire 偏移同步 24px、退场改 200ms 加速+微缩）。主题色零改动（Fluent token 块原样）；ETI 弹簧物理本来即 Apple 级未动
- **移动端（mobile 仓）**：新建 `ui/theme/Motion.kt`（FAST 180/BASE 360/SLOW 550 + CubicBezierEasing(0.16,1,0.3,1) Decel/Standard/Exit + spring 轻阻尼 + rememberReducedMotion 读 ANIMATOR_DURATION_SCALE）；NavHost 全局转场（推入右滑 360ms 减速+淡入、退场 220ms 加速淡出，reduced→None）；LoginScreen 留白/标题字阶/按钮 52dp 14dp 圆角/邀请码字段 AnimatedVisibility；CalendarScreen 月切换 AnimatedContent 方向感知滑动；DayScreen 行距 16dp+animateItem；SettingsScreen Section 卡 16dp 圆角+节距 16；AddTodo 留白 24dp；小组件内边距 10dp/标题 12sp
- **Windows 端（除桌面日历）**：新建 `src/ui/theming/Motion.h`（kFast/Base/SlowMs + BezierSpline 精确复刻 decel/exit 曲线 + reduced() 复用 fluent SPI 探测 + windowIn/fadeIn 淡入 helper，落定即摘特效）；SettingsDialog showEvent 淡入 + QStackedWidget 页切换 fadeIn + 样式表圆角微调（导航 6px/分组容器 12px/工具钮 6px）；BoxManagerDialog showEvent 淡入。桌面日历模块（CalendarPanel/Renderer 等）按用户裁定豁免未动
- **验证**：GAH 网页 = 代码改造落定（gateway 随生产 exe 重启后生效，深/浅两态浏览器截图未单测）；移动端 build 绿 + 模拟器实测（16dp 卡片圆角/节距/翻月 AnimatedContent 无崩溃；动效为时序呈现截图无法单帧取证）；Windows 端全量重链绿（首轮 GoodyBox.exe 被在跑实例锁文件 LNK1104，杀实例重链 15:25）+ domain_tests 绿 + 新 exe 拉起（PID 26560）
- **相关坑**：P-130/P-131（本会话早前）｜ **遗留**：GAH 网页深/浅两态浏览器截图验证未做（改造以 CSS/JS 代码审读为主）；其余对话框（SyncAccountDialogs 等）可后续接 motion::windowIn

### T-145 移动端待办小组件重设计（占满宽 + 设置进 App + 单实例 + 冻结器根修）
- **执行智能体**：Agent_20261212125300
- **起因**：用户报「点显完成后整卡卡死」（点隐完成/今日全部切换/点标头唤 App 全失灵）+ 三决议「占满整行宽、卡上设置迁 App 内、全桌面仅允许一张」
- **根因（冻结器）**：App 退后台后进程被缓存应用冻结器冻住（实测全部线程停 `do_freezer_trap`、cgroup.freeze=1），卡上广播型 action（actionRunCallback）被系统**押后到下次解冻才投递**——桌面观感即「点了没反应，几分钟后突然全生效」（解冻态点击秒执行的 A/B 实锤）
- **改动（mobile 仓）**：①widget_info 撤 targetCellWidth 改 minWidth=360dp 钳位（**500dp 超出行宽会被 Pixel 启动器整只剔除 picker**，Gmail/Google 之间空位实拍；360dp=常见行宽，任意列数网格放置即满行）②卡上双 pill 撤除，TodoListWidget 只剩标头（clickable 进 App）+列表；③范围/显完成两设置迁 SettingsScreen 新「桌面小组件」节（collectAsState 即改即刷）④勾选框改经 **WidgetActionActivity（Theme.NoDisplay 跳板）**：activity 启动系统必解冻→toggleDone 落库（刷新随仓库出口）⑤单实例：provideGlance 检 getGlanceIds>1，非首张渲染「桌面只允许一张待办卡片」占位
- **验证**：放置即满行（HostView 67→1013 与工作区严丝合缝实拍）；标头点击进 App ✓；登录+加待办→卡片即时出现任务行 ✓；**T-145b 三反馈轮**（用户实测后追加）：①卡片勾选「回弹不生效」＝冻结器押后广播（P-129 家族），勾选改走 NoDisplay 跳板后 logcat 实锤 `WidgetActionActivity uuid=… extraKeys=[todo_uuid,…]` 落库翻转持久 ✓，另修跳板前置副作用（taskAffinity=""+excludeFromRecents+noHistory，勾完不再把 App 顶前台，dumpsys 实证前台仍 launcher）②新增待办撤卡片弹窗改独立页 AddTodoScreen（+ → add/{date} 路由 → 整页表单保存回列表，实测全流程 ✓）③点任务条目不再进 App（TaskRow 撤 clickable；标头行保留，实测行点击前台仍 launcher ✓）④设置页「桌面小组件」节实测：切「显示已完成」→ 卡片即时隐藏 done 项 ✓⑤单实例实测：第二张卡渲染「桌面只允许一张待办卡片，请移除这一张」✓
- **相关坑**：P-130/P-131（sdkmanager stdin/模拟器增量装）｜ **遗留**：旧卡须删重加才吃新尺寸（provider info 在 bind 时读）

### T-144 同步页「服务器地址」登录后不回流（真机反馈修复）
- **执行智能体**：Agent_20261212125300
- **结果**：✅ 根因=字段仅页面构造时装填（SettingsDialog.cpp:876），登录/注册窗就地改地址写 ini 后无回读，字段停留 placeholder（INI 实证已落 serverUrl）；修=afterAuth 单点补 setText 回读（有意不放 refreshAccount——其挂每秒状态拍会砸用户输入）；增量重链 GoodyBox 目标换装拉起（exe 14:10，PID 25380）
- **相关坑**：无 ｜ **待用户**：重新走一遍登录流（或退出登录再登录）验证字段即时回流

### T-143 本机父目录重建 + 三仓就位 + SDK 补齐 + 三端构建拉起（C 机 E:\GoodyBox）
- **执行智能体**：Agent_20261212125300
- **结果**：✅ 整仓搬入 desktop\（c19eb57 干净；旧 build 树 1.66G/dist 0.6.1 包/垃圾日志/.venv 清约 2.5G）+ 克隆 server/mobile；装 Gradle 8.10.2 于 D:\Gradle + 用户级 gradle.properties 落代理；修 Maven settings.xml 陈旧代理 7897→17890；SDK 补齐 emulator+system-images;android-35;google_apis;x86_64（3.5G）+AVD goodybox-api35（Pixel 6）；**三端构建**：desktop CMake 全量重链 Release（GoodyBox.exe+域测）、server `mvn package` 42MB fat jar（63 测绿 56.7s）、mobile `assembleDebug` apk 12.5MB（3m04s）；**三端拉起**：server 18080（对齐 App 默认 10.0.2.2:18080）health 200+e2e 注册 e2etest 返 token 200、模拟器装 apk 启动登录页渲染截图 ✓、GoodyBox.exe 拉起进程在位
- **相关坑**：P-128~P-131 ｜ **遗留**：本机 server 为会话内后台进程（长期跑按 server/README 自启）；mobile 仓 .gitignore 未覆盖 .kotlin/；本机 AGENTS.md Maven 行过时（路径 apache-maven-3.9.16、已配代理 17890）待用户更新

### T-142 应用内更新私有仓凭据（GitHub token 内建 + 下载走 API 资产端点）
- **执行智能体**：Agent_20261211202500
- **结果**：✅ Settings 新增 update/githubToken（通用页「GitHub 更新令牌」卡，PasswordEchoOnEdit，自有持久化即写即生效）；UpdateChecker/Downloader 有 token 带 Bearer、空=匿名（公开仓零影响）；installerUrlFromAssets 改取 assets[].url（API 资产端点）+ Downloader 补 Accept: octet-stream——私有仓 web 直链 browser_download_url 对 token 拒收（404 实证），API 端点带 Bearer 实测 206 双通；门禁域测 149 绿（夹具同步改 url）；本机 ini 已落 git 存凭据（gho_ 经典令牌）
- **相关坑**：P-127

### T-141 桌面端 v0.7.0 发版（版本 bump + 门禁 + Inno 打包 + GitHub Release）
- **执行智能体**：Agent_20261211202500
- **结果**：✅ 版本两处 bump 0.7.0；门禁 vitest 238 绿/tsc 净/域测 149 绿；perf 基线 257ms·972MB 无劣化（12-02 对照）；ISCC 打包 dist/GoodyBox-Setup-0.7.0-20261211_2110.exe（49,630,953B）；提交 d674229 + tag v0.7.0 已推，Release（id 478208807）经 API 发布+资产上传毕；生产实例已重启 0.7.0 构建
- **相关坑**：P-126
- **遗留**：私有仓下应用内「检查更新」匿名 404 必然失效（v0.6.1 起旧状）——已由 T-142 内建凭据解决

### T-137 设置界面重构+文案润色（通用四项/收纳盒独立页/实时重绘/ⓘ/文案润色 14 处）
- **执行智能体**：Agent_20261210215000
- **结果**：✅ 用户六条反馈全落地（通用外观组/收纳盒独立页/主题实时重绘/SettingCard ⓘ 化/全软件 >10 字提示润色 14 处回写）；build 0 警+ctest 149 绿；已随 fe9fbec 上库。需求单：[requirements/20261210-settings-general-revamp.md](../requirements/20261210-settings-general-revamp.md)
- **相关坑**：无 ｜ **遗留**：ⓘ 图标位置（贴标题非贴控件）已由 T-138 批随批修复

### T-136 四配色方向全量落地（宣纸墨朱/松烟青瓷/黛夜鎏金/暮山紫替换旧四主题）
- **执行智能体**：Agent_20261210215000
- **结果**：✅ CalendarTheme 四方向×明暗+FluentTheme 八套+托盘菜单 QSS 收编+周末列新增+待办三色随主题；build 0 警+ctest 149 绿；已随 7a9af2e 上库；色卡原型入库 原型/色卡/。需求单：[requirements/20261210-palette-four-directions.md](../requirements/20261210-palette-four-directions.md)
- **相关坑**：无 ｜ **遗留**：深色 accent 实底文字=墨字（对比度）；旧主题 id 一律回退 paper

### T-134 同步体系完善落地（401 失效弹窗 + 30min 探针 + 对账退避）
- **执行智能体**：Agent_20261210110000
- **结果**：✅ 按设计决策文档（F:\GoodyBox\docs\design\GoodyBox待加入设计.md）批 A2/B2 落地：①401 失效感知链路补全——handleAuthLost 文案统一"登录已失效，请重新登录"（协议 v1.2 契约）+ AppServices.syncAuthLostPrompt 槽 → MainWindow 模态单按钮弹窗 → SyncLoginDialog 重登 → notifySettingsChanged 广播复活同步；三路并发去重护栏 m_authLostPrompted（login/register/logout finish 三复位点，改密入口 token 空早退故无需第四处）②30 分钟状态探针（探针=普通对账，pull 即过服务端 token 校验=隐式状态查询）③对账退避 30s→60s→120s→300s 封顶（纯函数 nextReconcileBackoffMs 落 SyncEngine.h 可单测；401 清 token 门控天然不进退避；与长轮询唤醒通道 5s→60s 退避职责分界注释）
- **相关坑**：无新增 ｜ **验证**：build-check 构建 0 错 + ctest domain_tests 147/147（146+1）；验收代理四项状态推演全绿（断网爬梯不堆积/非开关变更不打断爬梯/401 全链与退避零纠缠/探针与长轮询并存双向护栏收敛）；生产树未动（exe 18:01 旧链，待用户优雅退出后重链编入）
- **遗留**：改密失败 401 不收口（既有行为，错误就地显示不触发失效链，观察项待用户裁决）

### T-081 钩子 DLL 孤儿态根修（宿主死亡自检+撤子类化+自卸载）
- **执行智能体**：Agent_20261209150500
- **结果**：✅ calendar_hook.cpp 三处——①RefreshHostHandle：按共享头 hostWnd 维护宿主进程句柄（SYNCHRONIZE，GetWindowThreadProcessId **出参**取 pid），1s 看门狗每秒刷新+WaitForSingleObject 判死亡；②EnsureInit 成功后 LoadLibrary **自持引用**（实测宿主强杀时系统摘钩即刻卸载 DLL，1s 粒度看门狗永远抢不过，消息窗+定时器滞留成悬垂 wndproc=P-080 闪退机制；自持后系统卸载不归零）；③OrphanShutdown（explorer 桌面线程上下文）：停看门狗→CleanupExplorer 撤双子类/GDI/映射→销毁消息窗→FreeLibraryAndExitThread 归零卸载
- **相关坑**：无 ｜ **验证**：强杀 GoodyBox 后 2 秒内日志三行（host process died→orphan cleanup→self-unload）+ explorer 模块表 GoodyBoxCalendarHook 零残留 + explorer 存活响应；重拉 GoodyBox 重注入/dock 全链 ✓；构建零警告
- **遗留**：优雅 STOP 路径 pin 常驻（清理后零活动滞留，无害）；GoodyBox 自身静默死亡的根因（P-105 前半段）不在本修复范围，孤儿后果已根除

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
> 更早：T-114~T-122 → [handover/archive/tasks-114-122.md](handover/archive/tasks-114-122.md)

> 更早：T-107~T-113 → [handover/archive/tasks-107-113.md](handover/archive/tasks-107-113.md)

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
- **孤儿态根修已落地（12-09 19:0x，T-081）**：钩子 DLL 自持引用+宿主死亡自检+撤子类化+自卸载（见 T-081 历史条目）；真机强杀验证 2 秒内自卸载零残留、explorer 稳定。宿主静默死亡的前半段根因仍未定（候修观察）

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

### P-126 perf_baseline 在无运行实例时挂死——--quit 弹「未在运行」模态框
- **关联任务**：T-141 ｜ 记录智能体：Agent_20261211202500
- **现象**：发版跑 perf 基线（当时无实例在跑）脚本 3 分钟无输出；进程树=python 等一个 GoodyBox.exe（弹窗进程），采样永不开始。
- **原因**：`GoodyBox.exe --quit` 在无在跑实例时 OpenEventW 失败 → 弹「GoodyBox 未在运行」模态 MessageBox（main.cpp 预 QApplication 路径）等人工点确认；脚本 `capture_output` 的 subprocess.run 等进程退出 → 挂死。历史上发版总带着在跑实例，从未踩中。
- **解决**：脚本 kill_existing 先 tasklist 探测有实例才发 --quit（顺带统一 GBK 解码）；当场强杀弹窗进程解锁（预 QApplication 无钩子，安全）。教训：**调试器式的"退出指令"也有自身 UI 交互面，脚本化前先核它的无实例分支**。

### P-127 私有仓 Release 资产 web 直链对 token 拒收——API 资产端点才是双通路
- **关联任务**：T-142 ｜ 记录智能体：Agent_20261211202500
- **现象**：`browser_download_url`（github.com/…/releases/download/…）带 `Authorization: Bearer <token>` 第一跳即 404（同 token 打 api.github.com 正常）。
- **原因**：github.com web 端点不认该 OAuth 令牌（gho_ 经典令牌）作下载凭据；私有仓资产的正路是 **API 资产端点** `api.github.com/…/releases/assets/<id>` + `Accept: application/octet-stream`（公开仓匿名/私有仓 Bearer 双通，实测 206）。
- **解决**：installerUrlFromAssets 改取 assets[].url，Downloader 补 Accept 头。教训：**"下载直链"与"API 资产端点"在私有仓下不是一回事，凭据下载一律走 API 端点**。

### P-128 Maven 全局 settings.xml 陈旧激活代理——端口漂移后全量下载拒连
- **关联任务**：T-143 ｜ 记录智能体：Agent_20261212125300
- **现象**：mvn 下载报 `Connect to 127.0.0.1:7897 failed: Connection refused`，而本机代理实际在 17890。
- **原因**：`D:\Maven\apache-maven-3.9.16\conf\settings.xml` 有 `<active>true</active>` 代理指向旧 Clash 端口 7897；MAVEN_OPTS 的 -D 属性覆不过 settings.xml 的 active 代理。
- **解决**：settings.xml 代理改 17890（id 同步改 local-proxy-17890）。教训：**代理端口漂移后，全局工具链里的旧端口是隐形地雷；报错里出现的端口号就是线索**（AGENTS.md「Maven 未配代理」记载已过时，待用户更新）。

### P-129 GRADLE_OPTS 代理属性进不了 daemon——Gradle 联网代理只认 gradle.properties
- **关联任务**：T-143 ｜ 记录智能体：Agent_20261212125300
- **现象**：GRADLE_OPTS="-Dhttps.proxyHost=…" 下 assembleDebug 仍解析不到 AGP 8.7.3（Google 仓直连被墙），curl 带代理却 200。
- **原因**：Gradle daemon 的 JVM 不继承客户端 GRADLE_OPTS 里的 -D 代理属性。
- **解决**：写用户级 `~/.gradle/gradle.properties`（systemProp.http(s).proxyHost/Port + nonProxyHosts localhost）并 `gradle --stop` 换新 daemon。教训：**Gradle 联网代理认 gradle.properties 的 systemProp.*，不认环境变量**。

### P-130 sdkmanager 非交互卡死在 stdin 许可提示——喂 `yes |` 管道解
- **关联任务**：T-143 ｜ 记录智能体：Agent_20261212125300
- **现象**：后台跑 sdkmanager 装系统镜像：进程活着、零出站连接、内存不动，永远不落盘。
- **原因**：装包时交互式许可确认读 stdin，后台无终端即无限阻塞（此前 `--licenses` 预先应答过也躲不过装包时的再次提示）。
- **解决**：`yes | cmd //c sdk_install.bat` 喂持续应答。教训：**sdkmanager 后台跑必须带 stdin 应答管道，装包提示与 --licenses 是两回事**。

### P-131 模拟器增量装 apk 报 StorageManager allocateBytes——`--no-incremental` 解
- **关联任务**：T-143 ｜ 记录智能体：Agent_20261212125300
- **现象**：`adb install -r app-debug.apk` 失败于 StorageManager.allocateBytes 栈，宿主盘与 /data 均有空间。
- **原因**：模拟器 fast-deploy 增量安装路径的已知毛病（与空间无关，报错误导）。
- **解决**：`adb install -r --no-incremental` 即 Success。教训：**模拟器上装 apk 遇 allocateBytes 报错先试 --no-incremental，别去清磁盘**；另 adb shell 路径参数在 Git Bash 被 MSYS 转换（/data→D:/Git/data，P-123 同族），须 `MSYS_NO_PATHCONV=1`。

> 更早热坑：P-089~P-099 → [handover/archive/pits-089-099.md](handover/archive/pits-089-099.md)
> 更早热坑：P-083/P-084/P-088 → [handover/archive/pits-083-088.md](handover/archive/pits-083-088.md)
> 更早热坑：P-072~P-082 → [handover/archive/pits-072-082.md](handover/archive/pits-072-082.md)

> 冷坑索引：P-001~P-020、P-024、P-026~P-027 → [handover/archive/pits-001-028.md](handover/archive/pits-001-028.md) ｜ P-008、P-021~P-023、P-025、P-029、P-031~P-035、P-038、P-039、P-046 → [handover/archive/pits-008-046.md](handover/archive/pits-008-046.md) ｜ P-054~P-061 → [handover/archive/pits-054-061.md](handover/archive/pits-054-061.md) ｜ P-062~P-071 → [handover/archive/pits-062-071.md](handover/archive/pits-062-071.md) ｜ P-101~P-104 → [handover/archive/pits-101-104.md](handover/archive/pits-101-104.md）

## 修改台账

> 维护智能体：Agent_20261117004800

> 更早台账（2026-11-01 ~ 12-03）→ [handover/archive/ledger-arch.md](handover/archive/ledger-arch.md)

| 时间 | 智能体 | 板块 | 操作 | 摘要 |
|---|---|---|---|---|
| 2026-12-12 15:5x | Agent_20261212125300 | mobile/repo(SyncEngine waitLoop 捕 Exception+reconcile 捕 ApiException+MainActivity ON_RESUME 对账) / 双向实测(冷启动手机勾选 6s 到桌面、桌面 CLI rev18 落服务器+手机拉取) / handover(T-147/台账) | 用户报「跨端勾选 3-5 分钟才同步（要求 30s）+ 老终端回线是否打乱」：T-147 修复与结论 | 长轮询协程会被 ApiException 静默杀死（原只捕 IOException）＝延迟元凶之一；B 结论=协议三层防护安全，边界=墓碑 90 天复活与落后时钟 pending 卡住；后台 30s 需前台服务（待用户决策） |
|---|---|---|---|---|
| 2026-12-12 15:0x | Agent_20261212125300 | mobile/widget(TodoListWidget 重设计+WidgetActionActivity 跳板+单实例占位) / mobile/ui(SettingsScreen 桌面小组件节+AddTodoScreen 独立新增页+DayScreen FAB 导航) / mobile/res(widget_info minWidth 360dp 钳位) / 模拟器(重放卡+全链验证) / handover(T-145/台账) | 用户三反馈「勾选回弹不生效/新增改独立页/行点击别进App」+三决议「占满宽/设置进App/单实例」：T-145 全落并真机验证 | 根因=缓存应用冻结器押后广播动作（do_freezer_trap 实拍）；勾选走 NoDisplay 跳板绕开；minWidth>行宽会被启动器剔除 picker（500dp 教训） |
| 2026-12-12 15:3x | Agent_20261212125300 | gah/web(动效 token 层+材质留白+微交互+focus-visible+reduced 全局归零+页过渡 scale/reduced 守卫) / mobile(ui/theme/Motion.kt 新建+NavHost 转场+Login/Calendar/Day/Settings/AddTodo 布局动效+小组件留白) / desktop/src/ui(theming/Motion.h 新建+SettingsDialog/BoxManagerDialog 淡入+页切换 fadeIn+圆角微调) / 本机(GoodyBox 重链 15:25 拉起 26560+domain_tests 绿) / handover(T-146/台账) | 用户令「按苹果设计美学重构 UI，主题色不动，除桌面日历外所有 UI+移动端小组件+GAH 网页」：T-146 三端批次 | 动效 token 三端同规范（180/360/550ms+bezier(0.16,1,0.3,1)）；Windows 减动态复用 fluent SPI 探测；桌面日历模块按裁定豁免；GoodyBox.exe 在跑锁文件致 LNK1104（杀实例重链老坑再证） |
|---|---|---|---|---|
| 2026-12-12 14:1x | Agent_20261212125300 | ui/settings(SettingsDialog afterAuth 补服务器地址回读) / 本机(GoodyBox 增量重链换装 exe 14:10 拉起 25380) / handover(T-144/台账) | 用户反馈「填好服务器地址之后这里没有自动填充」：同步页字段登录后回流修复 | 根因=字段仅构造时装填；INI 实证登录窗已写 serverUrl；防回归点=勿把回读塞进挂每秒拍的 refreshAccount |
|---|---|---|---|---|
| 2026-12-12 13:1x | Agent_20261212125300 | 本机(E:\GoodyBox 父目录重建+desktop 搬入+清理 2.5G) / 三仓(server+mobile 克隆) / 工具链(Gradle 8.10.2→D:\Gradle+~/.gradle/gradle.properties 代理+settings.xml 7897→17890) / server(mvn test 63 绿) / mobile(assembleDebug 出 apk 12.5MB) / handover(布局行/T-143/P-128/P-129/台账) | 用户令「整理目录，清理无用文件，下载必要SDK」：C 机三仓布局重建+构建链预热 | mobile 仓无 wrapper（本机直用 Gradle）；SDK 缺 emulator+AVD 列单待确认；desktop 下次构建全量重链 |
| 2026-12-12 13:4x | Agent_20261212125300 | SDK(emulator+镜像 android-35/google_apis/x86_64 3.5G+AVD goodybox-api35) / desktop(CMake 全量重链 Release 毕) / server(8080→18080 对齐 App 默认，e2e 注册 200) / 拉起(模拟器装 apk 启动登录页+desktop exe 进程在位) / handover(T-143 刷新/P-130/P-131/台账) | 用户令「全部安装构建拉起」：SDK 补齐+三端全量构建+三端拉起验证 | sdkmanager stdin 卡死=yes 管道解（P-130）；模拟器增量装 apk=--no-incremental 解（P-131）；desktop 早期 bat 中文注释 GBK 乱码=ASCII 注释解 |
|---|---|---|---|---|
| 2026-12-11 21:4x | Agent_20261211202500 | settings(updateGithubToken 两方法+通用页令牌卡) / update(Checker/Downloader Bearer+installerUrlFromAssets 改 API 资产端点+Accept octet-stream) / tests(夹具改 url,149 绿) / 本机(ini 落 git 存凭据 gho_,0.7.0 exe 重链拉起) / handover(T-142/P-127/版本行/台账) | 用户裁定「私有仓自留，你要加就加」：应用内更新内建凭据全落地 | web 直链 404 坑实证（P-127）；API 资产端点 206 双通；installerUrlFromAssets 契约变更=测试夹具同步改 |
| 2026-12-11 21:2x | Agent_20261211202500 | 版本(CMake+iss 两处 bump 0.7.0) / scripts(perf_baseline 无实例 --quit 挂死修复) / 门禁(vitest 238+tsc 净+域测 149 绿+perf 257ms) / dist(ISCC 打包 0.7.0-20261211_2110) / git(d674229+tag v0.7.0 推送) / release(API 建 Release 478208807+传资产 49,630,953B) / 本机(0.7.0 exe 拉起) / handover(版本行/T-141/P-126/台账) | 用户令「桌面端提交 release」：v0.7.0 全流程发版毕 | 私有仓匿名 API 404=应用内检查更新必然失效（旧状上报待裁决）；ISCC /D 开关 Git Bash 下被 MSYS 路径转换吞（MSYS_NO_PATHCONV=1 解，与 P-123 同族） |
| 2026-12-11 13:0x | Agent_20261210215000 | theming(fluentInputQss 加 QSpinBox 上下按钮宽高压零——用户反馈箭头看不清且不要，数字只手输) / 本机(--quit 重链 0 警 exe 拉起 44100) | 用户反馈字体大小等数字框步进箭头问题：全局输入 QSS 隐藏步进按钮（键盘上下键仍可增减） | 设置四框（字号/提前量/空闲阈值/保留天数）受益，一处 QSS 全窗生效 |
| 2026-12-11 12:5x | Agent_20261210215000 | settings(导航九项重排+快捷键并通用+GAH 页合一组+主题改名+删简介卡+openCalendarPage 修正) / harness(builtinTaskText 去参+kClosingTodoOff 退役) / inbox(todoOn 直写) / settings(Settings.agentTodoAutoManage 删) / gah(fs/grep extraRoots=数据目录+agents-seed 与 persona 授权口径) / tests(断言同步) / 本机(--quit 重链 0 警 exe 拉起 24272) / handover(T-140 行) | 用户六条设置重构：全落地 | grep 首版改 rootAbs 破坏结果前缀语义——测试当场抓，回退为两分支（工作区内原语义/附加根内搜索根改设）；误删 buildSearchPage 由 git HEAD 找回 |
| 2026-12-11 12:2x | Agent_20261210215000 | settings(撤内部工具页+Settings 门禁两方法删) / mcpserver(描述符补 module+cli 门禁读 ui-cli-tools.json) / gah(gateway /cli/tools+/cli/toggle+web MCP 页内部工具区) / tests(vitest 238/路由 49 条) / 本机(--quit 重链 0 警 exe 拉起 37524) / handover(T-139c 行) | 用户批注「内部工具迁 GAH 界面」：原生页撤、管理面迁 MCP 页、门禁存储迁 GAH 家 json——全落地 | fromLatin1 中文标题乱码随撤页消（新门禁文件为纯 ASCII 短名） |
| 2026-12-11 12:0x | Agent_20261210215000 | GahModule(theme 补 accentStrong 系) / gateway(七字段) / web(strong 注入+15s 轮询+浅色回退改中性) / tests(gateway 用例七字段) / 本机(--quit 重链 0 警 exe 拉起 46644) / handover(T-139b 行) | 用户截图报「选主题后 GAH 网页仍旧蓝」：根因=主按钮 accent-strong 未注入——补 strong 系下发+轮询跟随，旧蓝彻底清除 | 
| 2026-12-11 11:5x | Agent_20261210215000 | settings(配色下拉删色示例) / GahModule(ui-theme.json 主题通道+settingsChanged 挂钩) / module_gah(链接 ui_theming) / gah(gateway /ui/theme+web 浅色块+全文收起修复+19 处 ⓘ+收件箱撤派活) / tests(vitest 236) / 本机(--quit 重链 0 警 exe 11:4x 拉起 20108) / handover(头部/T-139 块/台账) | 用户六条真机反馈：色示例删除、GAH 网页随主题（浅/深+方向 accent）、全文可收回、ⓘ 收编 19 处、收件箱去派活——全落地 | 主题通道=ui-theme.json（网页刷新生效）；网页浅色中性=Fluent light 官方值； move 漏写源日期 bug（T-138）已修 |
| 2026-12-11 11:3x | Agent_20261210215000 | mcpserver(goodybox-cli.exe+九 mcp exe 删除+McpModules 精简) / todo(四工具直写+new_date/提案链退役) / settings(内部工具页) / gah(config 去 builtin+web 去内置卡+hub 用户自定义) / harness(提示词 CLI 口径) / GahModule(GOODYBOX_CLI+技能种子) / tests(ctest 149+vitest 235) / 本机(--quit 重链 0 警 exe 11:30 拉起 47720 清九个旧 mcp exe) / handover(头部/T-138 块/台账) | 用户 DEBUG「AI 控日历失败」+路线裁决「内置接口只用 CLI，内置 MCP 删除只留自定义」：提案弹窗链退役、CLI 直写即生效、设置新增内部工具页；ⓘ 位置修复随批 | move 分支首版漏 store.set(p.date, items)（源条目不消失）——测试当场抓住；agent 误派退役单已叫停还原 |
| 2026-12-10 23:1x | Agent_20261210215000 | settings(通用外观组+buildBoxPage+applyTheme 实时重绘+QToolTip) / core(Settings uiColorMode+uiColorSchemeDark 解析器+22 调用点迁移) / ui(SettingCard ⓘ 重写) / calendar(三态色残余清零) / 文案(448 候选三代理并行润色 14 回写) / tests(149 绿) / 本机(--quit 优雅退出+生产重链 0 警 exe 23:12 拉起 18988) / handover(头部/T-137 块/T-136 状态行/快照/台账) | 用户六条设置反馈：通用收拢四项、收纳盒独立页、主题实时重绘、三态随主题、小字改 ⓘ、全软件润色——全落地 | 颜色模式手动档其余窗口重开生效（同既有口径）；润色豁免=协议契约/提示词/日志/MCP 描述/短标题；占位符与 \n 全部原样 |
| 2026-12-10 22:4x | Agent_20261210215000 | theme(CalendarTheme 四方向表+FluentTheme 八套+fluentMenuQss) / renderer(周末列+三色随主题) / box(BoxRenderer 读表) / settings(配色方向接线) / tray(菜单 QSS) / tests(+3 用例 149 绿) / 本机(生产重链 0 警 exe 22:41 拉起 34092) / 原型(色卡四方向+淘汰两卡) / requirements(需求单) / handover(头部/快照 3 处/当前任务 T-136/历史 T-107~113 归档/台账) | 用户令「先落实这四个」（宣纸墨朱/松烟青瓷/黛夜鎏金/暮山紫，孔雀青/绛檀评「不好看」淘汰）→「已退出」令重链：四方向主题制全量落地并编入生产，build 0 警+ctest 149 绿 | 旧主题 id 一律回退 paper（代决）；深色 accent 实底文字改墨字（对比度）；树未提交待令；台账曾误顶掉 12-09 19:2x 行，当场补回 |
| 2026-12-10 21:4x | Agent_20261210215000 | git(desktop 6555e79..46dd289 两笔推送 / server eec45d4 P-002 入档推送，均走代理) / 原型(色卡四方向 HTML+PNG 渲染+WCAG 脚本验证) | 用户令「先推送提交」：desktop T-081b+账号弹窗互切两笔、server P-002 入档推送上库；随后色卡设计四方向交付（后续追加三方向，石墨暖铜撞车删除） | server 首次并行推送因 cd 竞态跑错仓库（Everything up-to-date 假象），核实后补推成功 |
| 2026-12-09 19:2x | Agent_20261209150500 | hook(calendar_hook.cpp 孤儿自检三件套) / 本机(生产 DLL 部署+强杀/重拉真机验证+explorer 21080/7220 重启链+截图澄清探针假 0) / handover(头部/历史 T-081/P-105 落地行/快照候修行/台账) / git(提交+推送 7440d05..) | 用户批注「开工」：T-081 钩子 DLL 孤儿态根修落地——宿主句柄守护+自持引用+死亡自检→撤子类→自卸载；真机强杀 2 秒内三行日志零残留、重拉重注入 ✓；构建零警告 | 途中抓出 GetWindowThreadProcessId 返回值（线程 id）误用；P-080/P-105 孤儿态滞留链路根除（宿主静默死亡前半段根因候修观察）；explorer 多代重启均正常（探针假 0 已澄清） |
| 2026-12-09 18:5x | Agent_20261209150500 | 本机(18:48 explorer 崩 c0000409+ZCode 挂起+GoodyBox/Java 同亡=P-105 三次实锤→GoodyBox 36912+Java 18080 重启恢复) / git(三仓推送：desktop 9158fce..152a6db、server 5127e40 首推、mobile de9daac 首推，均经代理 17890) / handover(P-105 三次实锤行/台账) | 用户报「卡死」→事件日志定位 P-105 家族第三次实锤（候修 T-081 升优先）；恢复双端后完成用户令「提交+开仓指引+推送」 | 三仓上库：desktop origin/master=152a6db、server=goodybox-sync-server(新私仓)、mobile=goodybox-mobile(新私仓)；18:48 事件细节见 P-105 三次实锤行 |
| 2026-12-09 18:1x | Agent_20261209150500 | core(sync 引擎两段式重写) / app(SyncModule 长轮询+两段式对账+改密槽/SyncClient wait·changePassword/AppServices 改密槽) / ui(三弹窗 SyncAccountDialogs+同步页重做) / tests(同步用例改写+四策略专项) / CMake(ui_settings 加文件) / server(全仓 Java 迁移+protocol v1.1+deploy 重写，提交 5127e40) / 本机(生产重链 0 警 exe 18:01+Java/MySQL 服务常驻 18080) / handover(头部/历史 T-132/当前任务/坑 P-125/台账剪切 ledger-arch) | 用户四点批注（同步策略/推送/登录拆弹窗+登录态/数据库分层）→ Java 21 迁移+两段式对账+长轮询+三弹窗全落地；Java 34 绿+桌面 146 绿+真机复验（重注册 18 条重上云，长轮询实测服务端→桌面 1.9s，墓碑传播无残留） | C2511 坑=P-125（前置声明作用域）；探测条目已墓碑清理；两仓桌面树未提交待令；server 已提交未推送 |
| 2026-12-09 14:5x | Agent_20261209144750 | requirements(需求单+需求书落盘+§4/§13 布局决议) / 父目录(整仓搬 desktop\+mobile\server\ 骨架仓 git init) / 本机(优雅退出 31832+侧车 10632→ini 保全→build 双树清→重配重链 0 警→ini 回填→拉起 19204+侧车 33284) / handover(头部/快照布局与生产行/历史 T-129/当前任务新块+T-128 重链项结清/台账) / _migrate_backup(迁移脚本+ini 备份) | 用户令「大目录分成三个小目录」：父目录式三仓落地（T-129）；三端同步需求书同步成稿 | git 树零改动无提交；_migrate_backup 留 ini 备份与迁移脚本（运行确认后可删）；ctest 未重跑（同源提交 12-08 已验 137 绿） |
