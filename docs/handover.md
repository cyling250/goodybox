# 项目交接文档

> 本文档由 AI 维护，用于任务交接。主档 ≤ 500 行，旧条目见 docs/handover/archive/（按编号按需检索，不通读）。
> 最后更新：2026-12-02 03:4x（T-106 /optimize 运行 #3 ✅ 四批全验收零回滚：6B 回归修复（空标题提示重入残留→单飞定时器）+Esc 透传+descLines 缓存+downloader 父挂+搜索首行选中、core 修复（12/25 圣诞节/IconService 缓存收口/注释失真）+4 用例 116 全绿（OCR/翻译/划词/图标响应侧抽纯）、UI 等价重构（editSheet 收编/字体族收敛/热键表驱动）；T-105 已重链拉起，T-106 待下次托盘退出重链） · Agent_20261202002700

## 项目快照

> 维护智能体：Agent_20261116165900

- **项目名称**：GoodyBox（T-086 定名；前身线：MySnipaste → Snipaste → GoodyBox；T-101 全库与数据身份统一洗名）
- **一句话描述**：Windows 全局实用小工具箱（常驻托盘、热键唤起、功能模块可拔插）——当前内置区域截图 + 本地离线 OCR（RapidOCR）+ 大模型翻译（OpenAI 兼容 / Anthropic 双协议）+ 贴图 + 活动监控（键入/时间线/OCR 快照本地日志）+ dsh 后台服务（T-074/T-078：Ctrl+G 唤起 + MCP sidecar + 官方桌面端编排）+ 桌面日历与代办提醒（T-054/T-088，照搬 E:\rlqd 注入机制）+ 收纳盒（桌面图标整理）+ 全盘文件秒搜（T-093，Everything 式 Alt+Q），持续新增小工具
- **开源协议**：GPL-3.0（2026-09-02 由 Apache-2.0 变更；衍生作品必须同协议开源，闭源商用不被允许）
- **当前版本**：0.6.0。版本号在**两处**需同步改：`CMakeLists.txt` 的 `project(... VERSION ...)`（经编译定义 `GOODYBOX_VERSION` 供托盘「关于」与更新检查取用）与 `packaging/GoodyBox.iss` 的 `#define MyAppVersion`
- **技术栈**：
  - C++17，代码统一在 `goodybox` 命名空间
  - Qt 6.8.3 LTS（LGPL 动态链接，本地免安装套件 `tools/qt/6.8.3/msvc2022_64`，不依赖全局 Qt）
  - CMake + MSVC（本机现用 VS 2026（build/CMakeCache.txt 已核），VS 2022 亦可，见坑 P-001）
  - OCR：RapidOCR-json v1.1.0（onnxruntime 静态单文件 16.8MB，hiroi-sora；QProcess 常驻子进程管道模式：stdin 发图片路径 JSON，stdout 读结果；协议与原 PaddleOCR-json 同构；简中配置启动（det v3/cls v3/rec v4 + dict_chinese，T-047 起 rec 切 v4——A/B 实测小字 CER 减半）；中/英模型随包，cht/japan/korean/cyrillic 四套未使用的 rec 已由 install_rapidocr.py 幂等裁剪（T-041，恢复 = 移除 TRIM_REC_MODELS 表重跑）；引擎 53MB 见 tools/rapidocr，空闲 3 分钟自动回收）
  - 翻译：大模型 API 双协议（设置 `translate/apiFormat`）——OpenAI 兼容 `/chat/completions` + Bearer（默认 DeepSeek，可换 Ollama 等）与 Anthropic `/v1/messages` + `x-api-key`（DeepSeek 兼容端点 / 官方 Claude）；`QNetworkAccessManager` 实现；请求显式关闭思考模式（`thinking` 字段，端点不支持时 400/422 降级重发），响应做 `<think>` 兜底清洗；提示词注入用户配置的翻译领域与专有名词术语表
  - 窗口/控件识别：Win32 窗口枚举（user32 + dwmapi）+ Windows UI Automation（UIA 控件树，系统组件无第三方依赖），实现见 `core/capture/SmartRectDetector`
  - 热键：Win32 `RegisterHotKey`（user32），经 `core/hotkey/GlobalHotKey` 封装（nativeEventFilter）
  - 设置持久化：QSettings 写 exe 同目录 `GoodyBox.ini`，单例 `core/settings/Settings`
- **架构概览**（分层 + 功能模块化：core 与 ui 各为静态库（ui 内按功能分库），依赖方向 ui → core；app 可执行承载组合根与功能模块）：
  - **功能模块**（`app/IFeatureModule` + `FeatureRegistry` + `AppServices`）：截图 CaptureModule / 贴图 PinModule / 划词翻译 SelectionTranslateModule / 活动监控 ActivityMonitorModule / dsh 后台服务 DshModule / 桌面日历 CalendarModule / 收纳盒 BoxModule / 全盘秒搜 SearchModule（T-093）八个自包含模块（`app/modules/`），各自注册热键、管理自己的窗口/钩子/事件过滤器（托盘菜单由组合根收口为设置/关于/退出）；MainWindow 是组合根（托盘 + 服务装配 + 模块注册 + 设置/关于/退出）。模块间互不 include，跨模块交互经 AppServices 能力槽（`captureActive`/`captureIntercept`/`lastCaptureRect`）与共享服务槽（`ocr`）；跨进程生效经 ExternalSyncWatcher dirty 协议（settings/calendar/box）；设置保存后组合根经 `AppServices::settingsChanged` 信号广播，有缓存外观的模块各自重应用。**拔插功能 = 组合根删一处 add() + CMake 删一个目标**；数据路径唯一出口 `core/paths/Paths`（P1-1，收口不改值：calendar/box 维持单层 env 口径），dsh 集成预置（patch/人格/工作区/调度）自包含 `app/modules/dsh/DshProvision`（P1-2：模板唯一归属 + 预置 JSON 纯函数可单测）
  - `app/MainWindow`（QObject，非窗体）＝应用控制器：系统托盘 + 模块装配
  - 截图主流程：`CaptureWindow`（全屏画布式编辑，内部按控制器拆分：SelectionController / AnnotationEditor / ToolDrawingController / TextEditingController / OcrController / OutputController）→ OutputController 产出到剪贴板/异步保存（编码落盘走线程池，会话指纹守卫）→ PinWindow 贴图（构造注入应用级共享 `RapidOcrService`，OCR 子进程全局唯一；OCR 面板/动效经 `OcrHostCallbacks` 窄接口注入 OcrController，CaptureContext 保持纯画布/选区共享态）
  - OCR 流程：OcrController → `RapidOcrService`（子进程）→ 识别文本以文本框覆盖画布，或打开 `OcrPanel` 文字栏；T-047 起监控快照取文升级——`UiaTextReader`（STA worker UIA：TextPattern→ValuePattern、IsPassword 判密、进程对号防串窗）为主路记 source:"uia"，截图+RapidOCR 兜底记 source:"ocr"（uia/ocr 双基线隔离）；`ClipboardListener` 增 clipboard.jsonl 流（300ms 防抖/OwnWriteGuard 自写排除/高熵打码/前 64KB 哈希去重）
  - 翻译流程：`Translator`（大模型 API，提示词=基础指令+领域/术语表；CaptureWindow 内嵌一例服务截图翻译，SelectionTranslateModule 内一例服务划词卡片，各自单消费者）→ OcrPanel（截图翻译）或 `TranslateCard`（划词翻译卡片，全局仅一张）；`SelectionTranslator` 负责模拟 Ctrl+C 抓取选中文本；目标语言在两处入口共享并持久化（`translate/targetLang`），切换即记忆；源语言不记忆，每次新任务重置为自动检测；语言显示名↔代码映射统一在 `core/translation/Languages.h`
  - dsh 流程（T-074/T-078，旧 Goody 助手域已整体退役）：DshModule 后台服务——Ctrl+G 热键（T-087 固定常量，无自定义 UI）/设置页按钮唤起官方桌面端（未安装进 T-083 安装向导）+ MCP sidecar（goodybox_mcp_server 31 件工具（基础 7 + 域 24，T-088 起扩容）：活动数据/日报月报/**代办**/收纳盒/截图历史/翻译/系统设置）+ 官方桌面端编排（唤起/前置 + 预置链 P1-2 拆至 `DshProvision`：patch/AGENTS.md/数据迁移/工作区/**调度三件套（T-089：记录每小时/月报探查每天 4:00/待办自动管理每小时·设置开关）**五链幂等）；对话界面=官方 Electron 桌面端（不在本仓库）；悬浮球三件与心跳消费已退役（T-087），mcp.heartbeat 写入保留（协议身份）
  - 标注数据模型与渲染在 `core/annotation`（AnnotationCanvas / AnnotationItem / AnnotationPainter），UI 工具在 `ui/capture/tools`（ToolBase + ToolFactory + 各工具类）
- **目录含义**：
  - `src/main.cpp` — 程序入口
  - `src/app/` — 应用外壳（组合根）：MainWindow（托盘 + 模块装配）+ `IFeatureModule`/`FeatureRegistry`/`AppServices` 基础设施；CMake 目标：`goodybox_app_infra`（基础设施，可执行与测试共链）+ `goodybox_module_<id>`（每功能模块一个静态库，含其界面库）+ 聚合 `goodybox_modules`（T-036 起「拔插=删一个目标」字面成立）
  - `src/app/modules/` — 功能模块（capture 截图 / pin 贴图 / selectionTranslate 划词翻译 / activitymonitor 活动监控 / dsh 后台服务 / calendar 桌面日历 / box 收纳盒 / search 全盘秒搜 T-093），各自自包含
  - `src/core/` — 核心域静态库 `goodybox_core`（annotation 标注模型与渲染、box 收纳盒域、calendar 桌面日历域（农历/节气/节日、布局命中、任务与设置 JSON 存储，T-054；**代办提醒调度纯逻辑 TodoScheduler，T-088**）、capture 多屏捕获与窗口检测、hotkey 全局热键与全局鼠标钩子、monitor 活动监控（键盘钩子/文本镜像/输入状态机/前台跟踪/OCR 快照管线/UIA 取文与剪贴板流/JSONL 存储，T-045/T-047/T-066）、ocr OCR 服务、paths 路径单一出口（P1-1）、**search 全盘秒搜域（T-093：FileIndex 内存索引/SearchQuery 解析与纯匹配/UsnJournal $MFT 直读+USN 增量/SearchEngine worker 引擎/SnapshotSearcher MCP 免线程查询器）**、settings 设置、translation 翻译与划词翻译、update 自动更新（Release 检查/下载器/静默装编排，T-077））；旧 assistant Goody 助手域已随 T-074 删除批退役
  - `src/ui/` — 界面层按功能分库：`goodybox_ui_theming`（T-069 Fluent token 底座：FluentTokens/fluentTheme 明暗双套+通用 QSS 生成器+applyFluentWindowChrome，**全部 UI 配色唯一来源**，新窗口接法见 FluentTheme.h 头注释）/ `goodybox_ui_capture`（截图画布+工具栏+OCR 面板）/ `goodybox_ui_pin`（贴图窗口）/ `goodybox_ui_translate`（划词翻译卡片）/ `goodybox_ui_settings`（设置对话框：T-069 起左导航+SettingCard 分组卡片+ToggleSwitch，即时生效），`goodybox_ui_dsh`（T-083 安装向导 DshSetupWizard；悬浮球三件已退役，库名沿用）/ `goodybox_ui_calendar`（桌面日历：共享内存画布/渲染器/宿主控制器/**代办面板 CalendarTodoPanel + 提醒弹窗 TodoAlertDialog**，T-054/T-088）/ `goodybox_ui_box`（收纳盒：BoxPanel/渲染器/调整覆盖层）/ `goodybox_ui_search`（T-093 全盘秒搜：Spotlight 迷你搜索框 SearchWindow，引擎在 core/search）/ `goodybox_ui_shared`（DesktopSurfaceHost 贴壁纸表面宿主等；DesktopStack Z 序协调器已随球退役），聚合为 INTERFACE 目标 `goodybox_ui`
  - `src/mcpserver/` — dsh 能力桥：MCP stdio 协议 exe `goodybox_mcp_server`（工具前缀仍钉 `goodybox_*`，见移交备忘⑦；McpTools 纯函数库可单测 + McpToolsDomain 24 件域工具（T-088 增代办域 5 件、T-093 增全盘秒搜 1 件 goodybox_search_files，注册表单表追加），由 dsh mcp-manager 经 stdio 拉起，T-074）
  - `src/hook/` — 桌面日历 Explorer 注入 DLL 源码 `calendar_hook.cpp`（纯 Win32，CMake 目标 `goodybox_calendar_hook` → `GoodyBoxCalendarHook.dll` 与 exe 同目录，T-054）
  - `tests/` — QtTest 域逻辑单元测试（ctest 运行，`GOODYBOX_BUILD_TESTS` 默认 ON）
  - `src/resources/` — qrc 资源与图标：`app_icon.svg` 为应用图标源文件（「破框而出」设计，托盘/窗口图标直接引用，见 T-026）；`icons/` 为 24×24 工具条线性图标（svg）
  - `scripts/` — 依赖与工具脚本（install_qt.py / install_rapidocr.py / install_zxing.py / install_dsh.py（Node 24 + dsh 运行时）/ install_webview2.py（WebView2 loader）/ pack_dsh_runtime.py（dsh 运行时发版 zip）/ make_ico.py（svg→多帧 ico）/ perf_baseline.py（性能基线采样）；install_paddleocr.py 为旧引擎遗留备查），下载类走本机代理 `127.0.0.1:17890`
  - `tools/` — 第三方绿色套件（qt / rapidocr / zxing），不入库，由脚本生成（install_qt.py / install_rapidocr.py / install_zxing.py；install_paddleocr.py 为旧引擎遗留备查）
  - `packaging/` — Inno Setup 6 安装包脚本 `GoodyBox.iss`（T-086 改名；AppId 沿用发版历史 GUID 保证升级链连续），打包源为 `build/Release` 整目录，`Excludes` **逗号**分隔排除单测程序与开发/运行残留（`GoodyBox.ini` 含 API Key 严禁入包、webview2-data、tempGoodyBox、crash、`*.pdb`、调试日志、dsh_poc.exe；T-080 收口，P-078/P-079）；`GoodyBox.ico` 不再手工维护，由 `scripts/make_ico.py` 从 app_icon.svg 生成（Edge 渲染 512 主图 → Pillow 合成 7 帧，见 T-026）
  - `dist/` — 安装包输出（已忽略；2026-12-02 ls 核实本机 dist/ 目录已不存在——0.5.1 旧品牌包与 v0.6.0 安装包本机均已无，线上旧仓 Release 已随删仓消失，重出包待用户决策）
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
  - 测试：`ctest -C Release --test-dir build --output-on-failure`（域逻辑 QtTest——标注画板/日历农历与布局与存储与**代办调度与三色状态**/监控镜像与状态机/上屏 diff/翻译 think 清洗/更新版本比较/截图历史过期与标注/日历损坏档自愈/**MCP 代办五工具**/MCP 入参校验/默认文件名/路径出口/预置 JSON 纯函数/**托管三件套注入与开关同步**/托管任务升级/**全盘秒搜四用例（T-093：查询解析/索引快照往返/纯匹配/MCP 工具）**等，用例全清单见 tests/domain_tests.cpp 用例名；通过数以直跑 Totals 为准；**跑前先查 GetAsyncKeyState 无 Ctrl/Alt 残留**，见 P-046）
  - 运行：`build/Release/GoodyBox.exe`
  - 性能基线：`python scripts/perf_baseline.py`（启动耗时+内存采样，追加 temp_scripts/out/perf_baseline.jsonl；发版前跑一次对照历史）
  - 打包：`"D:\Inno Setup 6\ISCC.exe" packaging\GoodyBox.iss`（ISCC 6.7.3；输出 `dist/GoodyBox-Setup-<版本>.exe`）
  - Python 环境：项目根 `.venv`（Python 3.14，uv 管理；C 机（现托管机）Git Bash 的 uv/cmake 已在 PATH，python 用 `uv run`；11-30 旧机记录 Git Bash 无全局 python，兜底绝对路径 `D:\CMake\bin`、`D:\uv` 或临时 PATH）
  - UI 实拍冒烟脚本：`temp_scripts/script_ui_review_20261101.py`（模拟 F1 + 拖选区 + ESC，存 out/*.png）
- **当前状态**：远程 = `cyling250/goodybox`（2026-11-30 改名收尾接线，master+8 tags 已推；旧仓 cyling250/goodybox 已删，**v0.6.0 Release 随之消失、新仓暂无 Release**——UpdateChecker 指向新仓，0.5.1 装机用户收不到更新提示，重出包待用户决策）；T-078 M2 安装器编排已被 T-083 应用内安装向导替代（不再做）；**/optimize 全域优化已提交**（T-082，10 批，f5c47de；界面改动与两条异步路径待真机验证；台账 [docs/optimization/ledger.md](../optimization/ledger.md)）；**架构改造 Phase 1+2 已落地**（T-084/T-085，2026-11-30：计划评审修订 5bcdf7e + T-083 免验收 ff6f490 + 31ff32c/8700898/345c863/dd4f816；Phase 3 bundle 化待动工条件）；**T-088~T-093 已全部提交且本机已拉取**（2026-12-01，日历代办/AI 自动化/排版修/全盘秒搜，旧机产出，ctest 89 全绿）；**本机（C 机）build/Release = 7e6fc52（T-105）产物运行中（2026-12-02 03:01 重链拉起 PID 30056，生产树 ctest 112 绿）；T-106 改动未编入，待下次托盘退出重链**；无 CI；OCR 引擎缺失时不阻断构建（运行时提示不可用）；诊断探针已门控（`GOODYBOX_PROBE=1` 才装配）

## 历史任务

> 按任务组织（不是按对话），最新的在最上面。编号从 T-001 递增，永不复用。
> 注：本节由 git 提交历史（2026-08-06 ~ 2026-08-24，共 19 个提交）在交接文档首次创建时整理而成。
> 维护智能体：Agent_20261117004800

### T-106 /optimize 运行 #3：余量精读四批（回归修复+core 修复+测试补强+UI 重构）
- **执行智能体**：Agent_20261202002700
- **结果**：✅ 4 批全验收零回滚，提交 `1555546`（28 文件 +726/−288，未推送）：6B 回归修复（空标题提示重入残留→单飞定时器+成员基线；Esc 透传语义；descLines 排版缓存；downloader 父挂 progress；搜索首行选中）｜ core 修复（日历 12/25「圣诞夜」→「圣诞节」含断言同步、IconService.retainOnly 缓存收口防膨胀+占位块、SnapshotOcrPipeline 注释失真）｜ +4 用例 116 全绿（OCR 响应解析/翻译响应提取/划词轮询决策/图标 alpha 归一四处抽纯）｜ UI 等价重构（editSheet 收编 FluentTheme 双模板逐字节、日历字体族 12 处收敛、热键三链 kHotkeySpecs 表驱动）；降级 16 项复审：可动手 4 条已做、维持 3 条、关闭 1 条
- **相关坑**：P-100 ｜ 台账：[docs/optimization/ledger.md](optimization/ledger.md)（运行 #3 节：逐批明细、过滤记录、续接入口）

### T-105 /optimize 运行 #2：全域优化八批（测试+引擎+存储+MCP+UI+文档）
- **执行智能体**：Agent_20261202002700
- **结果**：✅ 8 批全验收零回滚（批 2 修改代理协议中断一次，主审接跑自测后照常独立验收），提交 `7e6fc52`（42 文件 +2358/−693，未推送）：+19 用例 93→112 全绿；秒搜引擎 5 缺陷（noUsn 活锁/整表回写/V2 越界/size UB/多点区间）、析构挂死 2s 上限、坏档 .bad 留证、DshProvision 坏档不覆写+种子标记后置+升级链去重 −18 行、MCP 协议帧抽纯+截图临时文件保留 10 张+日历外观字段、UI 三处失真文案+死 API+失败红字+空标题反馈+索引状态轮询+减少动效收编 FluentTheme；handover 484→316 压实、README 19 处修正
- **相关坑**：P-099 ｜ 台账：[docs/optimization/ledger.md](optimization/ledger.md)（运行 #2 节：逐批明细、降级 16 项、待决策 11 项、运行 #3 续接入口）

### T-103 桌面日历外观设置：配色方案 + 底板透明度（用户点名）
- **执行智能体**：Agent_20261201201000
- **结果**：✅ 三段推进一终案：22:41 四套配色 token 化 + 底板透明度滑杆（AppearanceOpacity 20–100%）→ 23:10 对齐 Fluent acrylic 强模糊配方 + 曜石重铸「松烟」（Everforest 色板，obsidian 别名兼容）→ 23:11 磨砂取中 +「毛玻璃关=清晰透视桌面」双模式 → 用户复验裁决删毛玻璃，终案（23:4x）只留透明度、纯透明直透真实桌面（glassEffect 字段留 MCP schema 兼容不消费）；ctest 全绿重链拉起
- **相关坑**：— ｜ 需求：计划确认 + 对话批注/裁决 ｜ 细档：[handover/t103_桌面日历外观.md](handover/t103_桌面日历外观.md)

### T-102 新 Logo「开盒惊喜」上线 + 图标管线 resvg 回退
- **执行智能体**：Agent_20261201201000
- **结果**：✅ 新 logo「开盒惊喜」（暗色玻璃方砖+琥珀开盒+盒口四芒星）app_icon.svg → make_ico.py 重出 7 帧 ico 全链生效（exe/安装器/qrc 托盘窗口图标），22:10 重链拉起；Edge headless 本机静默失效（退出码 0 无产物），make_ico.py 加 resvg 回退（Edge 先行、uv 临时环境兜底）
- **相关坑**：P-096 ｜ 需求：对话委托（无独立需求单）｜ 细档：[handover/t102_新Logo图标管线.md](handover/t102_新Logo图标管线.md)

### T-100 追加：提醒设置下沉输入区 + 卡片胶囊改纯展示
- **执行智能体**：Agent_20261201201000
- **结果**：✅ 卡片「全天/提醒」胶囊改纯展示（点击撤销菜单），提醒设置下沉底部输入区：提醒钮显当前提前量、弹选项菜单即选（新增态作下一条提前量默认，✏ 编辑态回填现值，变更即复位 notified），21:20 重链拉起；追加修快捷键页卡片标题/描述 QString::fromLatin1(中文) 界面乱码 → 改 fromUtf8，21:26 重链拉起
- **相关坑**：— ｜ 需求：对话批注（无独立需求单）｜ 细档：[handover/t100_代办输入区提醒.md](handover/t100_代办输入区提醒.md)

> 更早：T-101 → [handover/archive/tasks-101.md](handover/archive/tasks-101.md)
> 更早：T-100 → [handover/archive/tasks-100.md](handover/archive/tasks-100.md)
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

**在途一：T-074 DeepSeek Harness 全量照搬（M0-M3 全部落码，待用户真机验收）**
- 验收手册 docs/20261122-t074-m3-acceptance.md 七项，待用户按步验收后结算（窗口形态以 T-078 后为准：唤起官方桌面端）；进度块全文 → [handover/archive/current-t074-progress-20261121-22.md](handover/archive/current-t074-progress-20261121-22.md) ｜ 相关坑：P-072/P-073/P-074/P-075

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

**待开工：Phase 3 dsh bundle 化（动工条件未齐：P1/P2 代码已落地 ✅ + core 真机稳定一周（未满）+ 用户批准（未批））**
- P3-1 PoC 先行（activity_daily 单工具）；计划：[docs/design/20261130-architecture-refactor-plan.md](../design/20261130-architecture-refactor-plan.md) §Phase 3。Phase 2 已随 T-085 落地（dd4f816），用户侧下次 GoodyBox 启动会看到：日报任务 prompt 自动原位升级 v2 + AGENTS.md 托管基线刷新（均无需操作）

**T-095 代办卡片化真机验证（build-check 与 build/Release 双绿 ✅ 2026-12-01 14:21 重链并拉起 PID 7268（含 T-096 设置页口径文案）；仅剩交互验证待用户逐项）**
- 重链已完成：0 错 0 警，ctest 100%（build/Release 92 槽）；新版首启会自动执行托管链（待办 prompt v2 原位升级 + AGENTS.md 基线刷新，无需操作）
- ①卡片形态（圆角卡 + `::` 把手 + 标题行时间/提醒胶囊）与三色描边/文字；②点标题 300ms 平滑展开/收起简介，展开后点简介行内编辑、失焦即存；③把手拖拽换位（别的项让位、松手落位、顺序重启保持）；④卡体横滑删除（过 40% 项宽飞出收高）与点 ×/右键删除同款动画；⑤系统关「在 Windows 中显示动画」→ 全部直达终态；⑥键盘 ↑↓ 选行 / 空格拿起·移动·放下 / Esc 取消 / Delete 删除；⑦MCP `todo_add(title,desc)` 写入卡片展示、格子画标题（≤10 字纪律随托管 prompt v2 自动升级）；⑧旧档无损（title 空回退 text、无简介不展开箭头语义）

**本机（C 机）Phase 1 真机回归 + T-087 删球验证（build 根已迁 E:\goodybox 全新重建 ✅ 2026-12-01 T-094；build/Release 现 = 6bc1a34 产物运行中，T-105 改动待重链）**
- 2026-12-01 已拉起核验：进程稳定、dsh patch 自愈指新根 exe、无崩溃产物、悬空自启键已删；**余项待用户真机过**：**Ctrl+G 唤起桌面端** + 设置页 dsh 页无球开关且「打开」按钮可用 + 四预置幂等不受拆分影响 + 日报任务 prompt 自动原位升级 v2 + AGENTS.md 托管基线刷新（80 槽单测已兜底代码层；本机无 ini，翻译 API Key 需设置页重填——11-30 保全 ini 在旧机未随迁）

**T-105/T-106 /optimize 运行 #2+#3 真机验证（已提交；build/Release = T-105 产物运行中（03:01 重链拉起，生产树 ctest 112 绿），T-106 改动待下次托盘退出重链）**
- T-105 待真机项：①改键失败红字/成功灰档；②空标题占位红 2s 反馈；③索引状态 1s 轮询；④系统关动画→开关/卡片直达终态；⑤提醒弹窗两行省略；⑥空简介占位变清晰；⑦关于弹窗与托盘启停/空盒文案；⑧秒搜多点区间与超大 size 报错；⑨重建期间仅脏卷落盘；⑩MCP「换云白主题/调透明度」生效
- T-106 待真机项：①日历 12/25「圣诞节」；②非编辑态 Esc 关面板（语义新增）/编辑态取消不关窗；③空标题连按回车占位 2s 必还原（回归修复）；④内容搜索回车直达首条；⑤收纳盒翻页内存有界+离开条目重现图标恢复；⑥快捷键页五键等价重构真机抽查
- 代码行为类已由 116 用例锁定（运行 #2 +19、运行 #3 +4）

**T-082 遗留（/optimize 运行 #1）**：界面改动与两条异步路径（保存截图、截图历史 OCR）待用户真机验证；待用户决策与后置批见 [docs/optimization/ledger.md](../optimization/ledger.md)（运行 #1、#2 两节：待决策合计 11 项、降级 16 项）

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

**移交备忘**：①API Key：**本机（C 机）当前无 GoodyBox.ini**——11-30 由 D:\GoodyBox\GoodyBox.ini 原样复制保全的那份 ini 留在旧机，未随 T-088 fresh clone 迁来；翻译功能需在设置页重填 API Key（或从旧机拷 ini，未读内容口径不变）；红线不变（不入仓库、不许读取外传）；②重建前杀 GoodyBox.exe（旧名 GoodyBox.exe 同杀）+ RapidOCR-json.exe；③崩溃自诊日志在 build/Release/crash/（产物名 GoodyBox-*.dmp/.log）；④本机屏幕 150% DPI（物理=逻辑×1.5）；⑤跑 ctest 前 GetAsyncKeyState 自检无 Ctrl/Alt 残留（历史夜间实验曾泄漏修饰键卡下，见 P-046）；⑥桌面日历与 rlqd 复刻版/原版 DesktopCal 不可同时运行（都子类化同两个桌面窗口）；⑦**改名后的数据身份 pin 清单（T-086，勿"顺手统一"）**：QStandardPaths org/app=GoodyBox（数据根 %LOCALAPPDATA%\GoodyBox\GoodyBox）、GoodyBox.ini、tempGoodyBox、MCP 工具前缀 goodybox_*、serverInfo "goodybox"、窗口类名/mutex/共享段/hook DLL（GoodyBoxCalendarHook*）、CMake 中间库目标 goodybox_*、命名空间 goodybox、自启注册表键名 "GoodyBox"、dsh-setup 旧 zip 名——全部是数据/协议/运行时身份，改名换值=数据搬家或断链。安装版已于 2026-11-30 应用户要求卸载（unins000 静默卸 + 悬空自启键删除 + ini/tempGoodyBox 残留清理，D:\GoodyBox 全清）；现仅存开发实例 build/Release/GoodyBox.exe，自启如需在设置页重开（写同名 Run 键 GoodyBox）。桌面端 host 家 = `~/.dsh`（Paths::dshHome，patch 在 ~/.dsh/profiles/desktop/cordis.patch.yml）；%LOCALAPPDATA%\GoodyBox\GoodyBox\dsh 是成文/种子数据（digestDir）——**别按 P-073 时代的 dsh-home 口径去 %LOCALAPPDATA% 找 patch**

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

### P-083 任务编号并行抢占：落码注释全按被占用的编号写
- **关联任务**：T-088 ｜ 记录智能体：Agent_20261130230500
- **现象**：本会话落码期间按下一号 T-087 写注释，结算时发现删悬浮球会话已先入账
  T-087，全部注释与文档引用需整批改名
- **原因**：同日多会话并行开工，编号只存在于主档历史区，开工时无从得知别会话已取号
- **解决**：sed 全仓 11 文件 T-087→T-088 一趟改净。教训：**并行会话开工时先
  `git log --oneline -1` + 读主档历史区顶条确认下一可用号再落笔**；编号出现在注释里
  属正常，但长任务开工前对号是零成本动作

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

### P-081 官方桌面端运行中锁 mcp_server exe：P-075 的清 sidecar 解法不可用
- **关联任务**：T-084 ｜ 记录智能体：Agent_20261130172614
- **现象**：Phase 1 增量构建 LNK1104（build/Release/goodybox_mcp_server.exe 被占）；tasklist 见 DeepSeek Harness.exe ×5 常驻——用户正开着官方桌面端
- **原因**：dsh 桌面端 mcp-manager eager respawn 持有 server exe（P-075 同机理）；但 P-075 的「连 sidecar 一起杀」此刻等于杀用户正在用的桌面端，不可取
- **解决**：旁路构建目录 build-check 全量验证＋ctest，不碰 build/Release；真要重建 build/Release 须等 dsh 关闭。教训：**验证产物与运行产物分离，别为构建动用户会话**

### P-080 强杀宿主后 explorer 孤儿钩子 DLL 延迟 fail-fast → 桌面闪退
- **关联任务**：T-080、T-079 ｜ 记录智能体：Agent_20261129201800
- **现象**：20:28:51 explorer 崩溃重启（c0000409 ntdll fail-fast，任务栏/桌面消失秒回），
  时点=GoodyBox 被 taskkill /F 后 11 分钟（钩子 DLL 成孤儿仍子类化两个桌面窗口）；
  同日 19:23:10 已有一次 c0000005 于 GoodyBoxCalendarHook.dll_unloaded（卸载后代码被执行）
- **原因**：钩子 DLL 生命周期只有「正常 StopDock」一条优雅路径，宿主强杀/崩溃后的
  孤儿态无自检与停机协议，驻留代码/子类化状态悬空（T-079 只根修了宿主侧重建拓扑）
- **解决**：缓解=构建/强杀场景先走托盘优雅退出；根修列 T-081 候修（宿主死亡自检+
  撤子类化+孤儿自卸载）。教训：**注入式 DLL 的停机协议必须覆盖宿主暴毙分支**

### P-099 Git Bash 环境二连：裸调 build-check exe 报 127；后台代理 cwd 重置误落文件
- **关联任务**：T-105 ｜ 记录智能体：Agent_20261202002700
- **现象**：①`build-check/Release/goodybox_domain_tests.exe` 在 Git Bash 裸调 exit 127（Qt6Core.dll 在同目录仍拒载），ctest -V 同 exe 正常；②子代理构建命令因 cwd 重置+引号转义故障把日志/Testing/ 误写项目根
- **原因**：①msys 加载器对 PATH/工作目录组合的 DLL 解析怪癖；②子代理长会话 shell cwd 不保（cd 不跨调用持久），相对路径重定向落错位置
- **解决**：统计一律走 `ctest --test-dir build-check -C Release -V`；子代理工单强制日志绝对路径；误落文件由主审清理。教训：**验证命令给绝对路径模板，禁止相对重定向**

### P-100 Edit 工具大文件多段编辑混入 LF 行尾
- **关联任务**：T-106 ｜ 记录智能体：Agent_20261202002700
- **现象**：R3-4 对 100% CRLF 的 SettingsDialog.cpp 多段 Edit 后，新增行成 LF 且既有孤立 CR 被归一化
- **原因**：Edit 写入按 LF 生成新行，与既有 CRLF 混合（P-095 同族新变体，工具侧而非手术脚本侧）
- **解决**：修改代理 Python 字节扫描（bareLF 计数）自检出并按快照还原字节形态，验收实证 100% CRLF。教训：**CRLF 文件大改后跑行尾扫描，混入即按快照还原**

> 更早热坑：P-054~P-061 → [handover/archive/pits-054-061.md](handover/archive/pits-054-061.md)

> 冷坑索引：P-001~P-020、P-024、P-026~P-027 → [handover/archive/pits-001-028.md](handover/archive/pits-001-028.md) ｜ P-008、P-021~P-023、P-025、P-029、P-031~P-035、P-038、P-039、P-046 → [handover/archive/pits-008-046.md](handover/archive/pits-008-046.md) ｜ P-054~P-061 → [handover/archive/pits-054-061.md](handover/archive/pits-054-061.md) ｜ P-062~P-071 → [handover/archive/pits-062-071.md](handover/archive/pits-062-071.md) ｜ P-072~P-079、P-082、P-084、P-091 → [handover/archive/pits-072-091.md](handover/archive/pits-072-091.md)

## 修改台账

> 维护智能体：Agent_20261117004800

> 更早台账（2026-11-01 ~ 11-30）→ [handover/archive/ledger-arch.md](handover/archive/ledger-arch.md)

| 时间 | 智能体 | 板块 | 操作 | 摘要 |
|---|---|---|---|---|
| 2026-12-02 03:4x | Agent_20261202002700 | 头部 / 历史任务(T-106) / 当前任务(T-105/T-106 真机块并档) / 踩坑记录(P-100 入坑+P-078/079 归档 pits-072-091+索引更新) / 台账 / core(ChineseCalendar/IconService/SnapshotOcrPipeline) / ocr+translation(三件抽纯) / ui(九文件三件等价重构+R3-1 四件) / tests(+4 用例 116) / git(本笔提交) | T-106 /optimize 运行 #3 四批结算（R3-1 回归+小修/R3-2 core/R3-3 测试补强/R3-4 UI 重构），修改→验收全闭环零回滚 | ctest 116 全绿（112+4）；降级复审：可动手 4 做完、维持 3、关闭 1；观感/交互类待真机 |
| 2026-12-02 03:01 | Agent_20261202002700 | 快照(当前状态 build 句) / 台账 / 本机(build/Release 重链 T-105 产物 + PowerShell 拉起) | T-105 重链拉起：用户托盘退出条件满足，生产树 ctest 112 全绿，GoodyBox PID 30056 + mcp_server PID 33988 上线 | 观感类改动生效；PowerShell Start-Process 拉 GUI（P-090 口径） |
| 2026-12-02 02:5x | Agent_20261202002700 | 头部 / 快照(当前状态 build 句) / 历史任务(T-105) / 当前任务(T-105 真机块+回归块 build 句) / 踩坑记录(P-099) / 台账 / 全仓代码(36 文件：search 引擎/DshProvision/Settings/CalendarSettings/SmartRectDetector/mcpserver 四件/UI 七件/CMake 两件) / tests(+19 用例) / docs(README 19 处+handover 压实 484→316+design 状态注+ledger 运行 #2) / git(本笔提交) | T-105 /optimize 运行 #2 八批结算（测试保护网/搜索引擎/小修集合/DshProvision/MCP/UI 6A/UI 6B/文档），修改→验收全闭环零回滚 | ctest 112 全绿（基线 93+19）；构建 0 错 0 新警告；观感类待真机 |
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
