# 项目交接文档

> 本文档由 AI 维护，用于任务交接。主档 ≤ 500 行，旧条目见 docs/handover/archive/（按编号按需检索，不通读）。
> 最后更新：2026-12-28 20:3x（**代码卫生两轮 + P0 修复 + 三仓合并 + v0.8.4-debug 预发布**——第一轮代码卫生（构建产物 1.8GB/临时脚本 155 个/崩溃转储清理）与两轮架构评审（8 个审阅代理）；P0 修复 4 项（日历代办行号错位、mobile 改时间闹钟不重排、错过补弹、同步事务+僵尸恢复+LWW 时钟域、server 并发 push）；三仓合并远程 T-152/T-138 批并推送；本轮优化批（server 配置硬校验+墓碑底线+吊销设备清扫、mobile ID 64 位+Release R8 -73.7%+启动链+闹钟 requestCode 迁移、desktop MCP 双写收口+死代码清理）；门禁 域测 187/server 110/mobile 73 全绿，tag v0.8.4-debug + v0.8.1-debug + v0.2.0-debug 三端 Release（prerelease）已线上） · Agent_2026122820xx







## 项目快照

> 维护智能体：Agent_20261116165900

- **项目名称**：GoodyBox（T-086 定名；前身线：MySnipaste → Snipaste → GoodyBox；T-101 全库与数据身份统一洗名）
- **一句话描述**：Windows 全局实用小工具箱（常驻托盘、热键唤起、功能模块可拔插）——当前内置区域截图 + 本地离线 OCR（RapidOCR）+ 大模型翻译（OpenAI 兼容 / Anthropic 双协议）+ 贴图 + 活动监控（键入/时间线/OCR 快照本地日志）+ GAH 自研智能体管家（T-108：always-on 侧车 + 侧边栏网页（T-120 三分区）+ goodybox-cli 域工具直调）+ 桌面日历与代办提醒（T-054/T-088，照搬 E:\rlqd 注入机制）+ 收纳盒（桌面图标整理）+ 全盘文件秒搜（T-093，Everything 式 Alt+Q），持续新增小工具
- **仓库布局（T-129 起父目录式；T-143 本机重建）**：每机一个父目录（非 git 仓）下辖三仓；**本机 C 机父目录 `E:\GoodyBox`**（2026-12-12 重建：整仓搬入 desktop\，原 F:\GoodyBox 随 F 盘撤销）——`desktop\`（本仓，cyling250/goodybox）、`mobile\`（cyling250/goodybox-mobile，Kotlin+Compose，M3 一期已落码）、`server\`（cyling250/goodybox-sync-server，Java 21+Spring Boot 3.3.4+MyBatis-Plus，自 Node 版迁移，mvn test 63 绿）；三端同步需求书 [requirements/20261209-todo-cloud-sync-prd.md](../requirements/20261209-todo-cloud-sync-prd.md)（§13 决议记录）
- **开源协议**：GPL-3.0（2026-09-02 由 Apache-2.0 变更；衍生作品必须同协议开源，闭源商用不被允许）
- **当前版本**：0.8.4（2026-12-28 **debug 预发布**：tag v0.8.4-debug（指 b9b3a1a）+ Release 线上（prerelease=true，latest 端点仍返回 v0.8.2），资产 GoodyBox-Setup-0.8.4-20261228_2014.exe 96,131,xxxB / SHA256 64e559a5…b95db248d（ISCC 前已跑 pack_gah_runtime.py 铺 GAH 侧车 + 随包 Node v24.19.0）；内容=代码卫生两轮大扫除（架构评审 5 代理 + P0 修复 4 项）+ 三端合并远程 T-152/T-138 批 + 本轮优化批（server 配置硬校验/墓碑底线/吊销设备清扫、mobile ID 扩位/R8 加固/启动链/闹钟 requestCode 迁移、desktop MCP 双写收口/死代码清理/ID 扩位）；门禁 域测 187 绿/server 110 绿/mobile 73 绿/构建 0 警；验证通过后转正式。前版：v0.8.3-debug（c82c4f9，Release 484800650，78,526,080B）；v0.8.2 正式（tag 指 dbaef8b，Release 484544460，latest=v0.8.2，资产 78,543,064B；v0.8.2-debug 484369905 同资产；v0.8.1-debug 484224228 失效勿用））。版本号在**两处**需同步改：`CMakeLists.txt` 的 `project(... VERSION ...)`（经编译定义 `GOODYBOX_VERSION` 供托盘「关于」与更新检查取用）与 `packaging/GoodyBox.iss` 的 `#define MyAppVersion`。**私有仓更新凭据已内建（T-142）**：ini `update/githubToken`（通用页「GitHub 更新令牌」卡可改，本机已落 git 存凭据）；无 token=匿名仅公开仓可用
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
  - GAH 流程（T-108，M3 起 DSH 已退役）：GahModule 宿主——系统 node（≥24）拉起 gah/ 侧车（GAH_HOME=%LOCALAPPDATA%/GoodyBox/gah 独立家），stdout 捕获「gah gateway: <url>?token=」行，60s 看门狗+pidfile 孤儿收口；**凭据经环境变量注入不落盘**（DEEPSEEK/GLM 双名同值=translate/apiKey，用户决议同源）；**Ctrl+G 唤起智能体网页**（七栏目，浏览器），Ctrl+Alt+G 手动指令卡派活；agent 收件表（%LOCALAPPDATA%/GoodyBox/agent/inbox.json）60s 排空批≤4 投网关 /wake，失败退避 1m/5m/15m 三次进死信→托盘角标（D3）；发件箱 watcher（gah outbox/→防抖→安静时段+日上限节流→托盘气泡→sent/ 台账）；**三件套 GoodyBox 定时器接管**（每小时记录归纳/每日月报探查/每小时待办管理，判定纯函数agentharness::dueScheduledTasks，lastFired 持久 bookmarks 防重跑，prompt 模板唯一归属 AgentInboxModule常量区）；agent 经 shell 直调 goodybox-cli.exe（T-138 CLI 路线：域面 29 件 + GUI 需求核心面 2 件）写 digest 约定路径，桌面日历消费链不变；DSH 残留进程启动 5s 后台 sweep 清场（@deepseek-ai 标记认亲，已实测零残留）
  - 标注数据模型与渲染在 `core/annotation`（AnnotationCanvas / AnnotationItem / AnnotationPainter），UI 工具在 `ui/capture/tools`（ToolBase + ToolFactory + 各工具类）
- **目录含义**：
  - `src/main.cpp` — 程序入口
  - `src/app/` — 应用外壳（组合根）：MainWindow（托盘 + 模块装配）+ `IFeatureModule`/`FeatureRegistry`/`AppServices` 基础设施；CMake 目标：`goodybox_app_infra`（基础设施，可执行与测试共链）+ `goodybox_module_<id>`（每功能模块一个静态库，含其界面库）+ 聚合 `goodybox_modules`（T-036 起「拔插=删一个目标」字面成立）
  - `src/app/modules/` — 功能模块（capture 截图 / pin 贴图 / selectionTranslate 划词翻译 / activitymonitor 活动监控 / calendar 桌面日历 / box 收纳盒 / search 全盘秒搜 T-093 / gah GAH 宿主 T-108 / agentInbox 收件表 T-108 M2 / agentOutbox 发件箱 T-108 M2 / sync 待办云同步 T-130），各自自包含（共十一个，同 :34 功能模块清单）
  - `src/core/` — 核心域静态库 `goodybox_core`（annotation 标注模型与渲染、box 收纳盒域、calendar 桌面日历域（农历/节气/节日、布局命中、任务与设置 JSON 存储，T-054；**代办提醒调度纯逻辑 TodoScheduler，T-088**）、capture 多屏捕获与窗口检测、hotkey 全局热键与全局鼠标钩子、monitor 活动监控（键盘钩子/文本镜像/输入状态机/前台跟踪/OCR 快照管线/UIA 取文与剪贴板流/JSONL 存储，T-045/T-047/T-066）、ocr OCR 服务、paths 路径单一出口（P1-1）、**search 全盘秒搜域（T-093：FileIndex 内存索引/SearchQuery 解析与纯匹配/UsnJournal $MFT 直读+USN 增量/SearchEngine worker 引擎/SnapshotSearcher MCP 免线程查询器）**、settings 设置、translation 翻译与划词翻译、update 自动更新（Release 检查/下载器/静默装编排，T-077）、**sync 待办云同步域（T-130：SyncTypes 协议映射与 ai 滤网/SyncState 镜像+pending+游标持久化/SyncEngine detect-apply-push 纯函数）**）；旧 assistant Goody 助手域已随 T-074 删除批退役
  - `src/ui/` — 界面层按功能分库：`goodybox_ui_theming`（T-069 Fluent token 底座：FluentTokens/fluentTheme **四方向×明暗八套**（T-136，2026-12-10：paper/pine/gilt/dusk 方向真源=CalendarSettings.appearanceTheme，方向缓存经 setFluentPaletteDirection 同步）+通用 QSS 生成器（含 fluentMenuQss 菜单基线）+applyFluentWindowChrome，**全部 UI 配色唯一来源**，新窗口接法见 FluentTheme.h 头注释）/ `goodybox_ui_capture`（截图画布+工具栏+OCR 面板）/ `goodybox_ui_pin`（贴图窗口）/ `goodybox_ui_translate`（划词翻译卡片）/ `goodybox_ui_settings`（设置对话框：T-069 起左导航+SettingCard 分组卡片+ToggleSwitch，即时生效），`goodybox_ui_calendar`（桌面日历：共享内存画布/渲染器/宿主控制器/**代办面板 CalendarTodoPanel + 提醒弹窗 TodoAlertDialog**，T-054/T-088）/ `goodybox_ui_box`（收纳盒：BoxPanel/渲染器/调整覆盖层）/ `goodybox_ui_search`（T-093 全盘秒搜：Spotlight 迷你搜索框 SearchWindow，引擎在 core/search）/ `goodybox_ui_shared`（DesktopSurfaceHost 贴壁纸表面宿主等；DesktopStack Z 序协调器已随球退役），聚合为 INTERFACE 目标 `goodybox_ui`
  - `src/mcpserver/` — 内置域接口（T-074 建，T-120 域拆分，T-138 CLI 路线）：九模块 stdio server exe 已退役；工具本体保留在 `goodybox_mcpserver` 静态库（McpTools 纯函数 + McpToolsDomain 单表注册表 + McpModules 模块目录与旧名归一，归属按名前缀派生），薄入口 cli_main.cpp 出 goodybox-cli.exe——子命令=域工具名（`goodybox_` 前缀可省），域面 29 件（T-150 回补 activity/digest 五件）+ 核心面 2 件截图（需 GUI 进程，仅描述符）；AI 经 shell 直调，门禁=GAH 家 ui-cli-tools.json
  - `src/hook/` — 桌面日历 Explorer 注入 DLL 源码 `calendar_hook.cpp`（纯 Win32，CMake 目标 `goodybox_calendar_hook` → `GoodyBoxCalendarHook.dll` 与 exe 同目录，T-054）
  - `tests/` — QtTest 域逻辑单元测试（ctest 运行，`GOODYBOX_BUILD_TESTS` 默认 ON；149 用例（QtTest Totals，含 2 自动槽；T-136 后口径：+四方向主题与 Fluent 方向三用例））
  - `src/resources/` — qrc 资源与图标：`app_icon.svg` 为应用图标源文件（「破框而出」设计，托盘/窗口图标直接引用，见 T-026）；`icons/` 为 24×24 工具条线性图标（svg）
  - `scripts/` — 第三方依赖一键下载脚本（install_qt.py / install_rapidocr.py / install_zxing.py / install_webview2.py；install_paddleocr.py 为旧引擎遗留备查），走本机代理 `127.0.0.1:17890`
  - `gah/` — GAH 智能体内核（T-108：Node/TS 侧车，唯一运行时依赖 @modelcontextprotocol/sdk（MCP SDK），Node≥24 原生跑 TS；provider/loop/tools(围栏+ask_user+schedule_wake)/mcp(McpHub 仅用户自定义 server，内置九模块随 T-138 退役)/session(inbox 取即认领+drainer 单飞+store AppendLog)/usage(cost 估价+budget 预算闸+authError)/dream(做梦 v1：collect 收集切块/prompts 计划执行提示词/dream 两段式编排/state 游标)/gateway(chat·task·question·wake·feed·events·provider·mcp CRUD·usage/daily·dream 三端点)/compaction/spill 主动闸/skills/prompt 分层 + web/ 侧边栏单页（T-120 三分区+智能体设置页用量费用卡+上下文页做梦卡）+ admin/ 管理面模块 + vitest 247 用例；家目录 %LOCALAPPDATA%/GoodyBox/gah；模型 API 真源=家目录 config.json provider 节（T-120 网页唯一编辑口，env 兜底）；无历史定时 run 转录写 autolog/（按日分文件 30 天自清），主时间线只留对话与手动派活）
  - `tools/` — 第三方绿色套件（qt / rapidocr / zxing；DSH 时代的 node/dsh 已随退役摘除），不入库，由脚本生成
  - `packaging/` — Inno Setup 6 安装包脚本 `GoodyBox.iss`（T-086 改名；AppId 沿用发版历史 GUID 保证升级链连续），打包源为 `build/Release` 整目录，`Excludes` **逗号**分隔排除单测程序与开发/运行残留（`GoodyBox.ini` 含 API Key 严禁入包、webview2-data、tempGoodyBox、crash、`*.pdb`、调试日志、dsh_poc.exe；T-080 收口，P-078/P-079）；`GoodyBox.ico` 不再手工维护，由 `scripts/make_ico.py` 从 app_icon.svg 生成（Edge 渲染 512 主图 → Pillow 合成 7 帧，见 T-026）
  - `dist/` — 安装包输出（已忽略；仅保留最新一个安装包，发新包后删旧包）；现存 `GoodyBox-Setup-0.8.2-20261216_1441.exe`（12-16 预发布包 78,543,064B，含 GAH 侧车运行时；即线上 v0.8.2-debug 资产）；0.8.1/0.8.0 本地包已按纪律删除（线上资产仍在）；旧档：`GoodyBox-Setup-0.5.1-20261119_1618.exe` 存于某机 dist/（未标机器，12-05 未复核）；0.6.1/0.7.0 本地包随 F 盘撤销与重建清理（线上资产仍在）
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
  - 测试：TS 侧 `cd gah && npx vitest run`（247 用例）+ `npx tsc --noEmit`；C++ 侧 `ctest -C Release --test-dir build --output-on-failure`（184 槽：T-152 起 domain_tests.cpp 拆 **13 域 TU**——annotation/translation/monitor/calendar/mcp/search_usn/sync/agent_harness/capture_history/box/settings/theme/paths，全清单见 tests/domain_*.cpp 用例名；**跑前先查 GetAsyncKeyState 无 Ctrl/Alt 残留**，见 P-046；生产在跑时 C++ 验证走 `build-check` 旁路树；单测 exe 直跑需 Qt6Test.dll 不在部署面——惯例走 ctest）
  - 运行：`build/Release/GoodyBox.exe`
  - 调试退出（T-108，优雅、与托盘「退出」同链）：`build/Release/GoodyBox.exe --quit`（/quit 同认；taskkill 强杀仍是红线 P-080）
  - 性能基线：`python scripts/perf_baseline.py`（启动耗时+内存采样，追加 temp_scripts/out/perf_baseline.jsonl；发版前跑一次对照历史）
  - 打包：`"D:\Inno Setup 6\ISCC.exe" packaging\GoodyBox.iss`（ISCC 6.7.3；输出 `dist/GoodyBox-Setup-<版本>.exe`）
  - Python 环境：项目根 `.venv`（Python 3.14，uv 管理；C 机 Git Bash 的 uv/cmake 已在 PATH，python 用 `uv run`；11-30 旧机记录 Git Bash 无全局 python，兜底绝对路径 `D:\CMake\bin`、`D:\uv` 或临时 PATH）
  - UI 实拍冒烟脚本：`temp_scripts/script_ui_review_20261101.py`（模拟 F1 + 拖选区 + ESC，存 out/*.png）
- **当前状态**：远程 = `cyling250/goodybox`（master 已推至 **c82c4f9**（12-16 T-152 三仓批合并+发版：179dbae=merge T-152 三方收敛（撞号重编 T-152/P-136）、c82c4f9=v0.8.3-debug bump；其前 ebafbf9..7b216ae=v0.8.2 正式发版批（T-150 CLI 域面回补 P-134+T-151 shell 引号根修 P-135），e3a41d3=T-149 三仓开源准备），tag **v0.8.3-debug**（指 c82c4f9）/v0.8.2（正式，指 dbaef8b）/v0.8.2-debug/v0.8.1-debug 已推；**v0.8.3-debug pre-release 已线上（release_id 484800650，prerelease=true，资产 GoodyBox-Setup-0.8.3-20261216_2054.exe 78,526,080B，含 GAH 运行时铺装）；v0.8.2 正式（484544460，latest 端点=v0.8.2）/v0.8.2-debug（484369905）/v0.8.1-debug（484224228，失效勿用）保留；v0.8.0 正式 Release 仍在（479477372）**；v0.7.0 Release 线上仍在（478208807）；无 CI；**架构改造 Phase 1+2 已落地**（T-084/T-085）；T-104 网页版 DSH→T-108 GAH 全链落地（DSH 退役）；**私有仓更新凭据已内建（T-142）**——应用内「检查更新」可用（本机 build 树 ini 未落 token，凭据走 git 存证）；本机生产 = master **c82c4f9** 全量重链（12-16 21:0x 0.8.3 重链 0 代码警告，优雅退出换装→pack_gah_runtime 铺装+ISCC 34.6s 打包+拉起 PID 8004）；验证基线 **vitest 247 绿 / 域测 184 绿（13 域 TU） / tsc 净**（12-16 T-152 门禁）；OCR/zxing 引擎缺失时不阻断构建（运行时提示不可用/二维码不可用；本机 zxing 静态链入已装）；诊断探针已门控（`GOODYBOX_PROBE=1` 才装配）

## 历史任务

### T-151 shell 工具 Windows cmd 引号口径根修（定时三件套 12-12 起全败真凶）
- 执行智能体：Agent_20261216102200
- 结果：✅ GAH `shell.ts` Windows 分支改 `cmd /d /s /c "<command>"` + `windowsVerbatimArguments: true`（libuv 原口径把 command 内引号转义成 `\"`，cmd 不认，带引号路径命令全数「不是内部或外部命令」）；shell.test 补「引号路径开头+含空格参数」回归用例（vitest 239 绿+tsc 净），createShellTool 实跑定时任务三命令全部退出码 0；随 v0.8.2-debug 预发布上线（Release 484369905，ISCC 前补跑 pack_gah_runtime.py 铺 GAH 运行时，包 78,543,064B）；14:53 临时 CRON 触发真实调度 E2E 复核成功（记录归纳 run-finished 13 轮，dsh/daily/2026-12-16.md 1212B 生成，override 已恢复默认）；验证通过后转正式 **v0.8.2**（Release 484544460，prerelease=false，latest=v0.8.2）
- 相关坑：P-135 ｜ 细档：[handover/t151_shell_cmd_quoting.md](handover/t151_shell_cmd_quoting.md)

### T-150 定时三件套 LoopError 根修（CLI 域面漏登记五件数据工具 + CLI 数据根漂移）
- 执行智能体：Agent_20261216102200
- 结果：✅ activity_daily+digest 读写四件回归 CLI 域面（tools 24→29）+ cli_main 补 org/app 名修数据根漂移（digest_list 恒空同源 bug）+ 活体 AGENTS.md 旧名/旧授权政策同步；域测全绿（新增 CLI 域面必含断言+分发往返用例），12-12 18:00 起全数 LoopError 的归纳/月报任务自愈；**已随 v0.8.1-debug 预发布上线（Release 484224228，本机 0.8.1 拉起）**
- 相关坑：P-134 ｜ 细档：[handover/t150_cliface_missing_tools.md](handover/t150_cliface_missing_tools.md)
- T-151 更正：本条所称「12:00 起自愈」已证伪——12:00/14:00 定时任务仍败，真凶为 shell.ts cmd 引号口径（P-135），T-151 根修后生效

### T-152 三应用优化（/optimize）desktop 批：D1-D7 七批（原号 T-150，与线上定时三件套撞号重编）
- 执行智能体：Agent_20261214120000
- 结果：✅ 七批全过零回滚——domain_tests 拆 13 域 TU（147 槽逐名守恒）、DSH+ensureMeta 死代码退役 699 行、测试网 +11 槽/+8 用例（ctest 183/vitest 246）、Esc 激活护栏与日历导入/服务器地址护栏、gah P-122 解析序对调等六修、UI 动效按压态刻度归一、README 九处失真清零；12-14 批完成后未提交，12-16 并入 master（含 T-150/T-151 上线修复三方收敛），随 v0.8.3-debug 发布
- 相关坑：无新增（P-136 补编，原编 P-134 撞号重编）｜ 台账：[docs/optimization/ledger.md](optimization/ledger.md) #7 运行记录

### T-149 三仓开源准备（LICENSE 补齐 + README 公开化 + 推送）
- 执行智能体：Agent_20261212213900
- 结果：✅ mobile/server 补 GPL-3.0 LICENSE（与桌面仓同版原文，md5 三仓一致）+ License 章节/badge；三仓 README 清理开发痕迹（跨仓 `../` 相对路径→姊妹仓库 GitHub 链接、E 机/F 盘构建手册→通用构建指引、T-1xx/M3 内部任务号与"用户裁定"措辞、个人代理端口）；三仓提交并推送上库
- 相关坑：无新增 ｜ 备注：mobile 仓无 Gradle Wrapper，README 构建指引写 Android Studio / 本机 Gradle 路线

### T-148 v0.8.0 三端构建提交发布
- **执行智能体**：Agent_20261212195000
- **结果**：✅ desktop/mobile 双仓 v0.8.0 线上 Release——desktop master=52caec7+0c22bd2（release_id 479477372，资产 GoodyBox-Setup-0.8.0-20261212_2059.exe 67,911,915B）、mobile master=dc7bb0d+c817a6a（首个 Release id 479481829，资产 GoodyBox-Mobile-0.8.0-debug.apk 12,492,999B，versionCode=2/versionName=0.8.0 aapt 实证）；门禁 vitest 238 绿/tsc 净/域测 149 绿/perf 411ms·504MB（本机首测基线，OCR 懒启动未计）
- **相关坑**：P-132/P-133 ｜ 流程：域测抓出 T-147 遗漏（agentHarnessBuiltinTaskText 断言 bash 旧口径未跟 cmd 提示词，夹具当场补齐）；发布前 diff 清点摘除 main.cpp T-147 临时诊断（硬编码本机路径的 qDebug 落文件 handler），带病首包 2056 已删、重出 2059；ISCC 参数走 MSYS_NO_PATHCONV=1（P-123 同族）；资产上传 urllib 代理写超时=curl -T 解（P-133）

### T-138~T-140 AI 日历 CLI 路线 + GAH 网页主题化 + 设置重构二批（v0.7.0 内容）
- **执行智能体**：Agent_20261211202500
- **结果**：✅ 已提交 0c42c1b 并随 v0.7.0 发版（2026-12-11）——31 件域工具 CLI 子命令化直写即时生效+提案弹窗链退役；GAH 网页配色随主题（浅/深+四方向 accent）；设置九导航重排/快捷键并通用/GAH 页三卡合一/归纳待办并默认任务
- **细节**：[handover/archive/current-superseded-1212.md](handover/archive/current-superseded-1212.md)

### T-147 跨端同步时效修复 + 老终端回线安全性结论（移动端为主）
- **执行智能体**：Agent_20261212125300
- **结果**：✅ 跨端勾选 3-5 分钟 → **2.5 秒**（桌面 CLI done 真差异 → 服务器 rev19 → 手机后台对账 cursor=19，全程实测）；老终端回线协议安全结论 + 后台常驻前台服务（specialUse）落地
- **相关坑**：P-136（原编 P-134，撞号重编）｜ 细档：[handover/t147_跨端同步时效.md](handover/t147_跨端同步时效.md)

### T-146 三端 UI「Apple 风格」重构（布局+动效，主题色零改动；桌面日历模块豁免）
- **执行智能体**：Agent_20261212125300
- **结果**：✅ 三端动效 token 同规范（FAST 180/BASE 360/SLOW 550ms + bezier(0.16,1,0.3,1)）——GAH 网页动效层+材质留白+微交互、mobile Motion.kt+NavHost 转场、Windows Motion.h+SettingsDialog/BoxManagerDialog 淡入；主题色零改动、桌面日历豁免，Windows 全量重链绿+domain_tests 绿
- **相关坑**：P-130/P-131 ｜ 细档：[handover/t146_动效体系.md](handover/t146_动效体系.md)

### T-145 移动端待办小组件重设计（占满宽 + 设置进 App + 单实例 + 冻结器根修）
- **执行智能体**：Agent_20261212125300
- **结果**：✅ 小组件占满整行宽（minWidth 360dp 钳位，HostView 67→1013 满行实拍）+ 设置迁 App「桌面小组件」节 + 单实例占位 + 冻结器根修（勾选改 WidgetActionActivity NoDisplay 跳板，logcat 实锤落库持久）
- **相关坑**：P-130/P-131 ｜ 细档：[handover/t145_小组件重设计.md](handover/t145_小组件重设计.md)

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

> 更早：T-123~T-131 → [handover/archive/tasks-123-131.md](handover/archive/tasks-123-131.md)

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

> 维护智能体：Agent_20261216201200

**（当前无进行中任务）**

- 最近结项：T-152 三仓批次合并入库 + v0.8.3-debug 预发布（2026-12-16，见历史任务）
- T-138~T-140 细节 → [handover/archive/current-superseded-1212.md](handover/archive/current-superseded-1212.md)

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

### P-136 GUI exe 的 qDebug(stderr) 重定向不可靠——桌面链路观测先落文件日志（原编 P-134，与 T-150 CLI 漏登记坑撞号，重编 P-136）
- **关联任务**：T-147 ｜ 记录智能体：Agent_20261212125300（T-147 会话发现，工单 D8 补编号）
- **现象**：GUI exe 的 qDebug 默认不走 stderr、重定向捕获不可靠——T-147 排查桌面同步链路时日志拿不到手，观测缺口无正解。
- **原因**：Windows GUI 子系统无控制台，qDebug 输出通道随启动方式漂移，stderr 重定向依赖不得。
- **解决**：桌面同步链路观测先落文件日志（T-147 排查期临时 handler 即此产物，其防残留教训另见 P-132）；教训：**GUI exe 的观测面必须显式落文件，stderr 重定向不可依赖。**

### P-134 T-138 CLI 化漏登记——定时三件套全数「未知工具」空转烧满回合上限
- **关联任务**：T-150 ｜ 记录智能体：Agent_20261216102200
- **现象**：2026-12-12 18:00 起每 2 小时的归纳/月报任务全数 LoopError「超过回合上限 32」，daily 日报自 12-11 断更；同期能力面测试（31 件断言）一直绿，无人察觉。
- **原因**：T-138 只把这 5 件描述符留在 MCP 死面（mcpToolDescriptors，无进程暴露）、CLI 域注册表漏登记——「两表并集=31」的测试口径下缺件不报错，CLI 实际只剩 24 件；AI 照提示词调 activity_daily 即「未知工具」，反复重试烧满回合。
- **解决**：5 件迁入 domainToolRegistry（分发到既有 run* 实现）+ cli_main 补 setOrganizationName/Name（数据根漂移致 digest_list 恒空，同源 bug）+ 域测新增「CLI 域面必含清单」断言；教训：**描述符表与分发表分离时，测试必须分别断言两表，并集口径会掩盖单表缺件**。

### P-135 Node spawn(cmd, ["/c", command]) 把 command 内引号转义成 \"，cmd 不认——带引号路径命令全数失败
- **关联任务**：T-151 ｜ 记录智能体：Agent_20261216102200
- **现象**：定时三件套照提示词 `"%GOODYBOX_CLI%" ...` 调用，cmd 回 `\"F:/.../goodybox-cli.exe\" 不是内部或外部命令`，烧满 32 回合 LoopError；T-150 修好 CLI 工具面后 12:00/14:00 仍败。
- **原因**：`shell.ts` 用 `spawn(cmd, ["/c", command])`，libuv 对含空格的 command 参数整体再加引号并把内部 `"` 转义为 `\"`（cmd 不认 `\"`）；此前用 Python 探针/旧 shell 用例命令不带引号故未暴露。
- **解决**：Windows 改 `spawn(cmd, ["/d","/s","/c", '"'+command+'"'], {windowsVerbatimArguments:true})`（/s 只剥外层引号，内部 `\"` JSON 转义留给命令）；shell.test 补引号路径+含空格目录回归用例；教训：**cmd /c 传整串命令切勿让 libuv 自动加引号——必须 windowsVerbatimArguments + /d /s /c 外包一层引号**。

> 更早热坑：P-089~P-099 → [handover/archive/pits-089-099.md](handover/archive/pits-089-099.md)
> 更早热坑：P-083/P-084/P-088 → [handover/archive/pits-083-088.md](handover/archive/pits-083-088.md)
> 更早热坑：P-072~P-082 → [handover/archive/pits-072-082.md](handover/archive/pits-072-082.md)
> 归档：P-105 实锤细节、P-117/P-118、P-123~P-133（已收敛坑全文）→ [handover/archive/pits-117-133.md](handover/archive/pits-117-133.md)

> 冷坑索引：P-001~P-020、P-024、P-026~P-027 → [handover/archive/pits-001-028.md](handover/archive/pits-001-028.md) ｜ P-008、P-021~P-023、P-025、P-029、P-031~P-035、P-038、P-039、P-046 → [handover/archive/pits-008-046.md](handover/archive/pits-008-046.md) ｜ P-054~P-061 → [handover/archive/pits-054-061.md](handover/archive/pits-054-061.md) ｜ P-062~P-071 → [handover/archive/pits-062-071.md](handover/archive/pits-062-071.md) ｜ P-101~P-104 → [handover/archive/pits-101-104.md](handover/archive/pits-101-104.md）

## 修改台账

> 维护智能体：Agent_20261117004800

> 更早台账（2026-11-01 ~ 12-03）→ [handover/archive/ledger-arch.md](handover/archive/ledger-arch.md)

| 时间 | 智能体 | 板块 | 操作 | 摘要 |
|---|---|---|---|---|
| 2026-12-28 20:3x | Agent_2026122820xx | 卫生(两轮：构建产物 1.8GB+临时脚本 155 个+崩溃转储+日志清零；gitattributes 三仓补齐；README MCP 段 11 处漂移重写；THIRD-PARTY-NOTICES 新建；rlqd 合规收口) / 评审(8 个代理：3 架构+5 代码级细审，产出 P0/P1/P2/P3 分级清单) / P0 修复(mobile 改时间动作错位+12h 宽限补弹+同步事务/僵尸恢复/LWW 时钟域；server 并发 push 撞键转 LWW+serverTime；desktop 日历代办行号错位) / 合并(三仓各并回远程 T-152/T-138 批，冲突：domain_tests.cpp modify/delete→测试迁 domain_calendar.cpp、protocol.md 版本记录、Remind.kt 汇总补弹+宽限) / 优化批(server 配置 @Validated+墓碑硬底线+吊销设备清扫+单实例文档；mobile ID 32→64 位+R8 -73.7%+启动链预热+闹钟 requestCode 持久化分配表；desktop MCP 双写收口+死开关清理+mcpNormalizeToolName 删除) / 门禁(域测 187 绿+server 110 绿+mobile 73 绿+构建 0 警) / 本机(重链 0.8.4→pack_gah_runtime 随包 Node v24.19.0→ISCC 68.9s 包 96,131,xxxB) / release(三端 prerelease：goodybox v0.8.4-debug+goodybox-mobile v0.8.1-debug+goodybox-sync-server v0.2.0-debug 首发布，资产均 uploaded) / handover(头部/当前版本/台账) | 用户令「帮我做代码卫生」→「审核架构」→「进一步精细审查」→「按照你说的优化」→「构建，走发布流程，三个组件都发布，并声明适配性」：卫生→评审→修复→优化→三端发版一条链毕 | 并发代理撞 mcpNormalizeToolName 判断（实测仅测试调用→删 C++ 侧，留 gah 侧真接线）；mobile 首轮编译炸 Intent.ACTION_TIME_SET 不存在（SDK 无常量）、且 ACTION_TIME_CHANGED 常量真实值恰是 TIME_SET 字符串→两者都挂字面量；mobile assembleRelease 撞 classes.dex 文件锁（旧 gradle daemon+火绒）→--stop 后过；release APK unsigned→debug keystore 签发可安装；allocateCode 复用分支漏保留段检查（新单测当场抓到） |
| 2026-12-16 21:2x | Agent_20261216201200 | desktop git(e3a41d3 工作树 54 文件批先快照 local/20261214-app-optimization 分支 06b89ab 再合并) / merge(179dbae：domain_tests.cpp 改删冲突按拆分结构落地、远程 T-150 两块新用例移植 domain_mcp.cpp、handover 三方收敛、撞号重编 T-152/P-136) / 三仓 git(desktop c82c4f9+tag v0.8.3-debug、mobile d08c2e0+f5bc6a8、server 9ff37a1+fc23176 全推走代理) / 门禁(vitest 247 绿+tsc 净+域测 184 绿+构建 0 警+server mvn 93 绿+mobile gradle 55 绿) / 本机(两次 --quit 换装均无守护重拉、0.8.3 重链 0 警→pack_gah_runtime 铺装→ISCC 34.6s 包 78,526,080B→拉起 PID 8004+GAH 4704) / release(REST+curl 建 pre-release 484800650+资产 state=uploaded) / dist(0.8.0 旧包按纪律删) / handover(头部/当前版本/当前状态/测试计数两处/当前任务/台账) | 用户令「本地和远程合并。合并通过后，本地拉起，推送，提交，发布DEBUG版本」：三仓批次并线+debug 发版一条链毕 | 本地 12-14 批 T-150 与线上 T-150 定时三件套撞号→重编 T-152（desktop/mobile 同步）；P-134 补编与线上 P-134 撞号→重编 P-136；ISCC /D 参数被 MSYS 路径转换炸「多脚本」（MSYS_NO_PATHCONV=1 解）；重链遭在跑实例锁 exe（LNK1104，--quit 后再链）；gh CLI 缺席→REST+git 凭据 curl 直调；测试门禁快照常用命令 222/142 计数陈旧当场刷新 247/184 |
| 2026-12-16 15:0x | Agent_20261216102200 | git(tag v0.8.2 推至 dbaef8b) / release(正式 Release id 484544460 prerelease=false + latest 端点=v0.8.2 + 复用资产 78,543,064B curl -T uploaded) / handover(头部/当前版本/当前状态/T-151/当前任务/台账) | 用户确认「正常了，请推送并发布」：v0.8.2 由 pre-release 转正式发布（14:53 真实调度 E2E 已验证） | 0.8.2-debug/0.8.1-debug 预发布保留未删 |
| 2026-12-16 14:5x | Agent_20261216102200 | gah(shell.ts Windows 分支 cmd /d /s /c + windowsVerbatimArguments；shell.test 补引号路径回归) / 门禁(vitest 239 绿+tsc 净) / 本机(杀 0.8.1 实例 → 重链 0.8.2 → pack_gah_runtime 铺 GAH 运行时 → ISCC 57.1s 包 78,543,064B → 拉起 PID 30008) / release(v0.8.2-debug pre-release id 484369905 + curl -T 资产 uploaded) / handover(头部/当前版本/当前状态/dist/T-151/P-135/台账/细档) | 用户报「依旧失败，没有修好」：定位真凶 shell.ts libuv 引号转义（非未拉起最新），根修+重启侧车+e2e 实跑原命令三连退出码 0，v0.8.2-debug 预发布 | 0.8.1-debug 失效且包漏铺 gah（pack_gah_runtime 漏跑）；T-150 曾误报「自愈」；dist 旧包按纪律删；树改动待提交 docs |
| 2026-12-16 11:4x | Agent_20261216102200 | git(desktop 9c907ee feat T-150 + 1c8d1de chore(release) bump + tag v0.8.1-debug 推送走代理) / 门禁(vitest 238 绿+tsc 净+域测全绿含新用例+perf 340ms·176MB 对照 411ms 无劣化) / 本机(杀 0.8.0 实例 PID 26420 → 全量重链 0.8.1 → ISCC 28.6s 出包 67,901,117B → PowerShell 拉起 PID 1612) / release(API 建 pre-release id 484224228 + curl -T 资产上传 state=uploaded 实证) / dist(旧 0.8.0 包按纪律删除) / handover(头部/快照四处/当前版本/T-150 结果行/台账) | 用户令「推送发布DEBUG版本」：v0.8.1-debug 预发布上线（版本号/门禁口径经 AskUser 跳过，按推荐项代决并记需求单） | cmd start 拉起被 MSYS 路径转换弄成 \\\\ 弹窗（改 PowerShell Start-Process 解）；--quit 后实例被守护重拉（改 taskkill /F）；发版脚本路径曾写错 temp_scripts 层级当场改 |
| 2026-12-16 10:3x | Agent_20261216102200 | mcpserver(domainToolRegistry 回补 5 件+moduleOf 前缀放宽+McpTools 死面撤 5 件 / cli_main 补 org/app 名+--data-root 注入 Paths override) / tests(+CLI 域面必含断言+分发往返用例，全绿) / 本机(goodybox-cli 重链+验证：tools 29 件/digest_list 真实清单/activity_daily since 增量/隔离写实测) / gah(活体 AGENTS.md 旧工具名+旧授权政策同步) / handover(头部/快照 4 处/T-150/P-134/台账/细档) | 用户报「定时三件套失败修一下」：LoopError 根因三层全数根修（CLI 域面漏登记 P-134+数据根漂移+活体 AGENTS.md 旧名），12:00 起归纳任务自愈 | GoodyBox.exe 零改动免重启；daily 目录测试残留文件已清；树未提交待令 |
| 2026-12-14 19:5x | Agent_20261214120000 | handover(主档 434→337/坑区 190→113/台账 35→30/P-136 补编/t147·146·145 细档/pits-117-133 分册) | /optimize 收尾压实：AGENTS 四节板块预算全面达标，字节级零丢失对账 | P-119~122 未收敛坑按「已收敛才归档」留主档；handover.md 实测 LF 按现状保留；P-136 原编 P-134 12-16 撞号重编 |
| 2026-12-14 19:4x | Agent_20261214120000 | tests(拆 13 域 TU) / src(死代码退役+Esc 护栏+导入护栏+地址校验+SyncModule 去重+QSaveFile) / gah(P-122 解析序+留痕+语义色+版本实化) / ui(动效 5 浮层+开关按压+刻度归一+关于框 chrome) / README(九处失真) / 台账(#7) | /optimize desktop 批 D1-D7 七批全过零回滚（ctest 183/vitest 246）｜ 12-16 并入 master（T-152，原号 T-150 撞号重编） | D5 验收叠 diff 归属误判经主审裁定纠正；D7 返工一轮（:260 三件套残留）；细节见台账 #7 |
| 2026-12-12 21:5x | Agent_20261212213900 | 三仓 README(desktop 6 处微创+相关仓库章节 / mobile 重写公开口径 / server 重写+测试数 34→60+ 校准 @Test 64) / 三仓 git(LICENSE+README+handover 提交推送走代理) / handover(server T-136+T-137、desktop T-149+台账) | 用户令「代理已开启，开发痕迹可以删掉再推送」：三仓开源前公开化毕并推送上库 | mobile 仓无 wrapper（README 走 Android Studio/本机 Gradle 路线）；gnu.org 在线校验因代理未起改用本机 TeX Live 原文逐字节比对（674 行/35149B 一致） |
| 2026-12-12 21:1x | Agent_20261212195000 | 双仓 git(desktop 52caec7+0c22bd2+tag v0.8.0、mobile dc7bb0d+c817a6a+tag) / 版本(两处 bump 0.8.0) / 门禁(vitest 238+tsc 净+域测 149+perf 411ms) / 打包(ISCC 2059 包 67.9MB；2056 带诊断包删除) / release(API desktop 479477372+mobile 479481829，资产 curl 上传) / 本机(0.8.0 exe 拉起) / handover(T-148+T-138~140 入历史、当前任务归档、P-132/P-133、快照三行、台账) | 用户令「构建提交推送发布」：v0.8.0 双仓发版毕（0.8.0/双仓发布范围经 AskUser 定档） | 域测夹具 bash 口径未跟 T-147 cmd 提示词（当场补齐）；main.cpp 临时诊断带病进首包（P-132）；urllib 大资产超时=curl 解（P-133） |
| 2026-12-12 15:5x | Agent_20261212125300 | mobile/repo(SyncEngine waitLoop 捕 Exception+reconcile 捕 ApiException+MainActivity ON_RESUME 对账) / 双向实测(冷启动手机勾选 6s 到桌面、桌面 CLI rev18 落服务器+手机拉取) / handover(T-147/台账) | 用户报「跨端勾选 3-5 分钟才同步（要求 30s）+ 老终端回线是否打乱」：T-147 修复与结论 | 长轮询协程会被 ApiException 静默杀死（原只捕 IOException）＝延迟元凶之一；B 结论=协议三层防护安全，边界=墓碑 90 天复活与落后时钟 pending 卡住；后台 30s 需前台服务（待用户决策） |
| 2026-12-12 15:3x | Agent_20261212125300 | gah/web(动效 token 层+材质留白+微交互+focus-visible+reduced 全局归零+页过渡 scale/reduced 守卫) / mobile(ui/theme/Motion.kt 新建+NavHost 转场+Login/Calendar/Day/Settings/AddTodo 布局动效+小组件留白) / desktop/src/ui(theming/Motion.h 新建+SettingsDialog/BoxManagerDialog 淡入+页切换 fadeIn+圆角微调) / 本机(GoodyBox 重链 15:25 拉起 26560+domain_tests 绿) / handover(T-146/台账) | 用户令「按苹果设计美学重构 UI，主题色不动，除桌面日历外所有 UI+移动端小组件+GAH 网页」：T-146 三端批次 | 动效 token 三端同规范（180/360/550ms+bezier(0.16,1,0.3,1)）；Windows 减动态复用 fluent SPI 探测；桌面日历模块按裁定豁免；GoodyBox.exe 在跑锁文件致 LNK1104（杀实例重链老坑再证） |
| 2026-12-12 15:0x | Agent_20261212125300 | mobile/widget(TodoListWidget 重设计+WidgetActionActivity 跳板+单实例占位) / mobile/ui(SettingsScreen 桌面小组件节+AddTodoScreen 独立新增页+DayScreen FAB 导航) / mobile/res(widget_info minWidth 360dp 钳位) / 模拟器(重放卡+全链验证) / handover(T-145/台账) | 用户三反馈「勾选回弹不生效/新增改独立页/行点击别进App」+三决议「占满宽/设置进App/单实例」：T-145 全落并真机验证 | 根因=缓存应用冻结器押后广播动作（do_freezer_trap 实拍）；勾选走 NoDisplay 跳板绕开；minWidth>行宽会被启动器剔除 picker（500dp 教训） |
| 2026-12-12 14:1x | Agent_20261212125300 | ui/settings(SettingsDialog afterAuth 补服务器地址回读) / 本机(GoodyBox 增量重链换装 exe 14:10 拉起 25380) / handover(T-144/台账) | 用户反馈「填好服务器地址之后这里没有自动填充」：同步页字段登录后回流修复 | 根因=字段仅构造时装填；INI 实证登录窗已写 serverUrl；防回归点=勿把回读塞进挂每秒拍的 refreshAccount |
| 2026-12-12 13:4x | Agent_20261212125300 | SDK(emulator+镜像 android-35/google_apis/x86_64 3.5G+AVD goodybox-api35) / desktop(CMake 全量重链 Release 毕) / server(8080→18080 对齐 App 默认，e2e 注册 200) / 拉起(模拟器装 apk 启动登录页+desktop exe 进程在位) / handover(T-143 刷新/P-130/P-131/台账) | 用户令「全部安装构建拉起」：SDK 补齐+三端全量构建+三端拉起验证 | sdkmanager stdin 卡死=yes 管道解（P-130）；模拟器增量装 apk=--no-incremental 解（P-131）；desktop 早期 bat 中文注释 GBK 乱码=ASCII 注释解 |
| 2026-12-12 13:1x | Agent_20261212125300 | 本机(E:\GoodyBox 父目录重建+desktop 搬入+清理 2.5G) / 三仓(server+mobile 克隆) / 工具链(Gradle 8.10.2→D:\Gradle+~/.gradle/gradle.properties 代理+settings.xml 7897→17890) / server(mvn test 63 绿) / mobile(assembleDebug 出 apk 12.5MB) / handover(布局行/T-143/P-128/P-129/台账) | 用户令「整理目录，清理无用文件，下载必要SDK」：C 机三仓布局重建+构建链预热 | mobile 仓无 wrapper（本机直用 Gradle）；SDK 缺 emulator+AVD 列单待确认；desktop 下次构建全量重链 |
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
