# 项目交接文档

> 本文档由 AI 维护，用于任务交接。主档 ≤ 500 行，旧条目见 docs/handover/archive/（按编号按需检索，不通读）。
> 最后更新：2026-12-01 20:10（T-100 代办编辑下沉输入区 + 输入区两行改版 + 设置导航滚动条根修 ✅ 20:05 重链——卡片只读化 + ✏ 回填编辑 + 标题 ≤10 字/简介 4 行/回车确认 Shift+Enter 换行；T-099 涉及的三钉死旧会话文件层清理完毕；ctest 全绿） · Agent_20261201201000

## 项目快照

> 维护智能体：Agent_20261116165900

- **项目名称**：GoodyBox（2026-11-30 由 PopTools 改名，T-086；前身线：MySnipaste → Snipaste → PopTools → GoodyBox）
- **一句话描述**：Windows 全局实用小工具箱（常驻托盘、热键唤起、功能模块可拔插）——当前内置区域截图 + 本地离线 OCR（RapidOCR）+ 大模型翻译（OpenAI 兼容 / Anthropic 双协议）+ 贴图 + 活动监控（键入/时间线/OCR 快照本地日志）+ dsh 后台服务（T-074/T-078：Ctrl+G 唤起 + MCP sidecar + 官方桌面端编排）+ 桌面日历与代办提醒（T-054/T-088，照搬 E:\rlqd 注入机制）+ 收纳盒（桌面图标整理）+ 全盘文件秒搜（T-093，Everything 式 Alt+Q），持续新增小工具
- **开源协议**：GPL-3.0（2026-09-02 由 Apache-2.0 变更；衍生作品必须同协议开源，闭源商用不被允许）
- **当前版本**：0.6.0。版本号在**两处**需同步改：`CMakeLists.txt` 的 `project(... VERSION ...)`（经编译定义 `POPTOOLS_VERSION` 供托盘「关于」与更新检查取用）与 `packaging/PopTools.iss` 的 `#define MyAppVersion`
- **技术栈**：
  - C++17，代码统一在 `poptools` 命名空间
  - Qt 6.8.3 LTS（LGPL 动态链接，本地免安装套件 `tools/qt/6.8.3/msvc2022_64`，不依赖全局 Qt）
  - CMake + MSVC（VS 2022，VS 2026 亦可，见坑 P-001）
  - OCR：RapidOCR-json v1.1.0（onnxruntime 静态单文件 16.8MB，hiroi-sora；QProcess 常驻子进程管道模式：stdin 发图片路径 JSON，stdout 读结果；协议与原 PaddleOCR-json 同构；简中配置启动（det v3/cls v3/rec v4 + dict_chinese，T-047 起 rec 切 v4——A/B 实测小字 CER 减半）；中/英模型随包，cht/japan/korean/cyrillic 四套未使用的 rec 已由 install_rapidocr.py 幂等裁剪（T-041，恢复 = 移除 TRIM_REC_MODELS 表重跑）；引擎 53MB 见 tools/rapidocr，空闲 3 分钟自动回收）
  - 翻译：大模型 API 双协议（设置 `translate/apiFormat`）——OpenAI 兼容 `/chat/completions` + Bearer（默认 DeepSeek，可换 Ollama 等）与 Anthropic `/v1/messages` + `x-api-key`（DeepSeek 兼容端点 / 官方 Claude）；`QNetworkAccessManager` 实现；请求显式关闭思考模式（`thinking` 字段，端点不支持时 400/422 降级重发），响应做 `<think>` 兜底清洗；提示词注入用户配置的翻译领域与专有名词术语表
  - 窗口/控件识别：Win32 窗口枚举（user32 + dwmapi）+ Windows UI Automation（UIA 控件树，系统组件无第三方依赖），实现见 `core/capture/SmartRectDetector`
  - 热键：Win32 `RegisterHotKey`（user32），经 `core/hotkey/GlobalHotKey` 封装（nativeEventFilter）
  - 设置持久化：QSettings 写 exe 同目录 `PopTools.ini`，单例 `core/settings/Settings`
- **架构概览**（分层 + 功能模块化：core 与 ui 各为静态库（ui 内按功能分库），依赖方向 ui → core；app 可执行承载组合根与功能模块）：
  - **功能模块**（`app/IFeatureModule` + `FeatureRegistry` + `AppServices`）：截图 CaptureModule / 贴图 PinModule / 划词翻译 SelectionTranslateModule / 活动监控 ActivityMonitorModule / dsh 后台服务 DshModule / 桌面日历 CalendarModule / 收纳盒 BoxModule / 全盘秒搜 SearchModule（T-093）八个自包含模块（`app/modules/`），各自注册热键、管理自己的窗口/钩子/事件过滤器（托盘菜单由组合根收口为设置/关于/退出）；MainWindow 是组合根（托盘 + 服务装配 + 模块注册 + 设置/关于/退出）。模块间互不 include，跨模块交互经 AppServices 能力槽（`captureActive`/`captureIntercept`/`lastCaptureRect`）与共享服务槽（`ocr`）；跨进程生效经 ExternalSyncWatcher dirty 协议（settings/calendar/box）；设置保存后组合根经 `AppServices::settingsChanged` 信号广播，有缓存外观的模块各自重应用。**拔插功能 = 组合根删一处 add() + CMake 删一个目标**；数据路径唯一出口 `core/paths/Paths`（P1-1，收口不改值：calendar/box 维持单层 env 口径），dsh 集成预置（patch/人格/工作区/调度）自包含 `app/modules/dsh/DshProvision`（P1-2：模板唯一归属 + 预置 JSON 纯函数可单测）
  - `app/MainWindow`（QObject，非窗体）＝应用控制器：系统托盘 + 模块装配
  - 截图主流程：`CaptureWindow`（全屏画布式编辑，内部按控制器拆分：SelectionController / AnnotationEditor / ToolDrawingController / TextEditingController / OcrController / OutputController）→ OutputController 产出到剪贴板/异步保存（编码落盘走线程池，会话指纹守卫）→ PinWindow 贴图（构造注入应用级共享 `RapidOcrService`，OCR 子进程全局唯一；OCR 面板/动效经 `OcrHostCallbacks` 窄接口注入 OcrController，CaptureContext 保持纯画布/选区共享态）
  - OCR 流程：OcrController → `RapidOcrService`（子进程）→ 识别文本以文本框覆盖画布，或打开 `OcrPanel` 文字栏；T-047 起监控快照取文升级——`UiaTextReader`（STA worker UIA：TextPattern→ValuePattern、IsPassword 判密、进程对号防串窗）为主路记 source:"uia"，截图+RapidOCR 兜底记 source:"ocr"（uia/ocr 双基线隔离）；`ClipboardListener` 增 clipboard.jsonl 流（300ms 防抖/OwnWriteGuard 自写排除/高熵打码/前 64KB 哈希去重）
  - 翻译流程：`Translator`（大模型 API，提示词=基础指令+领域/术语表；CaptureWindow 内嵌一例服务截图翻译，SelectionTranslateModule 内一例服务划词卡片，各自单消费者）→ OcrPanel（截图翻译）或 `TranslateCard`（划词翻译卡片，全局仅一张）；`SelectionTranslator` 负责模拟 Ctrl+C 抓取选中文本；目标语言在两处入口共享并持久化（`translate/targetLang`），切换即记忆；源语言不记忆，每次新任务重置为自动检测；语言显示名↔代码映射统一在 `core/translation/Languages.h`
  - dsh 流程（T-074/T-078，旧 Goody 助手域已整体退役）：DshModule 后台服务——Ctrl+G 热键（T-087 固定常量，无自定义 UI）/设置页按钮唤起官方桌面端（未安装进 T-083 安装向导）+ MCP sidecar（goodybox_mcp_server 30 件工具（T-088 起）：活动数据/日报月报/**代办**/收纳盒/截图历史/翻译/系统设置）+ 官方桌面端编排（唤起/前置 + 预置链 P1-2 拆至 `DshProvision`：patch/AGENTS.md/数据迁移/工作区/**调度三件套（T-089：记录每小时/月报探查每天 4:00/待办自动管理每小时·设置开关）**五链幂等）；对话界面=官方 Electron 桌面端（不在本仓库）；悬浮球三件与心跳消费已退役（T-087），mcp.heartbeat 写入保留（协议身份）
  - 标注数据模型与渲染在 `core/annotation`（AnnotationCanvas / AnnotationItem / AnnotationPainter），UI 工具在 `ui/capture/tools`（ToolBase + ToolFactory + 各工具类）
- **目录含义**：
  - `src/main.cpp` — 程序入口
  - `src/app/` — 应用外壳（组合根）：MainWindow（托盘 + 模块装配）+ `IFeatureModule`/`FeatureRegistry`/`AppServices` 基础设施；CMake 目标：`poptools_app_infra`（基础设施，可执行与测试共链）+ `poptools_module_<id>`（每功能模块一个静态库，含其界面库）+ 聚合 `poptools_modules`（T-036 起「拔插=删一个目标」字面成立）
  - `src/app/modules/` — 功能模块（capture 截图 / pin 贴图 / selectionTranslate 划词翻译 / activitymonitor 活动监控 / dsh 后台服务 / calendar 桌面日历 / box 收纳盒 / search 全盘秒搜 T-093），各自自包含
  - `src/core/` — 核心域静态库 `poptools_core`（annotation 标注模型与渲染、box 收纳盒域、calendar 桌面日历域（农历/节气/节日、布局命中、任务与设置 JSON 存储，T-054；**代办提醒调度纯逻辑 TodoScheduler，T-088**）、capture 多屏捕获与窗口检测、hotkey 全局热键与全局鼠标钩子、monitor 活动监控（键盘钩子/文本镜像/输入状态机/前台跟踪/OCR 快照管线/UIA 取文与剪贴板流/JSONL 存储，T-045/T-047/T-066）、ocr OCR 服务、paths 路径单一出口（P1-1）、**search 全盘秒搜域（T-093：FileIndex 内存索引/SearchQuery 解析与纯匹配/UsnJournal $MFT 直读+USN 增量/SearchEngine worker 引擎/SnapshotSearcher MCP 免线程查询器）**、settings 设置、translation 翻译与划词翻译、update 自动更新（Release 检查/下载器/静默装编排，T-077））；旧 assistant Goody 助手域已随 T-074 删除批退役
  - `src/ui/` — 界面层按功能分库：`poptools_ui_theming`（T-069 Fluent token 底座：FluentTokens/fluentTheme 明暗双套+通用 QSS 生成器+applyFluentWindowChrome，**全部 UI 配色唯一来源**，新窗口接法见 FluentTheme.h 头注释）/ `poptools_ui_capture`（截图画布+工具栏+OCR 面板）/ `poptools_ui_pin`（贴图窗口）/ `poptools_ui_translate`（划词翻译卡片）/ `poptools_ui_settings`（设置对话框：T-069 起左导航+SettingCard 分组卡片+ToggleSwitch，即时生效），`poptools_ui_dsh`（T-083 安装向导 DshSetupWizard；悬浮球三件已退役，库名沿用）/ `poptools_ui_calendar`（桌面日历：共享内存画布/渲染器/宿主控制器/**代办面板 CalendarTodoPanel + 提醒弹窗 TodoAlertDialog**，T-054/T-088）/ `poptools_ui_box`（收纳盒：BoxPanel/渲染器/调整覆盖层）/ `poptools_ui_search`（T-093 全盘秒搜：Spotlight 迷你搜索框 SearchWindow，引擎在 core/search）/ `poptools_ui_shared`（DesktopSurfaceHost 贴壁纸表面宿主等；DesktopStack Z 序协调器已随球退役），聚合为 INTERFACE 目标 `poptools_ui`
  - `src/mcpserver/` — dsh 能力桥：MCP stdio 协议 exe `goodybox_mcp_server`（工具前缀仍钉 `poptools_*`，见移交备忘⑦；McpTools 纯函数库可单测 + McpToolsDomain 24 件域工具（T-088 增代办域 5 件、T-093 增全盘秒搜 1 件 poptools_search_files，注册表单表追加），由 dsh mcp-manager 经 stdio 拉起，T-074）
  - `src/hook/` — 桌面日历 Explorer 注入 DLL 源码 `calendar_hook.cpp`（纯 Win32，CMake 目标 `poptools_calendar_hook` → `PopToolsCalendarHook.dll` 与 exe 同目录，T-054）
  - `tests/` — QtTest 域逻辑单元测试（ctest 运行，`SNIPASTE_BUILD_TESTS` 默认 ON）
  - `src/resources/` — qrc 资源与图标：`app_icon.svg` 为应用图标源文件（「破框而出」设计，托盘/窗口图标直接引用，见 T-026）；`icons/` 为 24×24 工具条线性图标（svg）
  - `scripts/` — 第三方依赖一键下载脚本（install_qt.py / install_rapidocr.py / install_zxing.py；install_paddleocr.py 为旧引擎遗留备查），走本机代理 `127.0.0.1:17890`
  - `tools/` — 第三方绿色套件（qt / rapidocr / zxing），不入库，由脚本生成（install_qt.py / install_rapidocr.py / install_zxing.py；install_paddleocr.py 为旧引擎遗留备查）
  - `packaging/` — Inno Setup 6 安装包脚本 `GoodyBox.iss`（T-086 改名；AppId **沿用 PopTools 时代 GUID** 保证升级链连续），打包源为 `build/Release` 整目录，`Excludes` **逗号**分隔排除单测程序与开发/运行残留（`PopTools.ini` 含 API Key 严禁入包、webview2-data、tempPopTools、crash、`*.pdb`、调试日志、dsh_poc.exe；T-080 收口，P-078/P-079）；`GoodyBox.ico` 不再手工维护，由 `scripts/make_ico.py` 从 app_icon.svg 生成（Edge 渲染 512 主图 → Pillow 合成 7 帧，见 T-026）
  - `dist/` — 安装包输出（已忽略；仅保留最新一个安装包，发新包后删旧包；本机现存旧品牌包 `PopTools-Setup-0.5.1-20261119_1618.exe`；v0.6.0 安装包本机与线上均已无——旧仓 Release 已随删仓消失，待重建后重出包）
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
  - 测试：`ctest -C Release --test-dir build --output-on-failure`（89 用例：域逻辑 QtTest——标注画板/日历农历与布局与存储与**代办调度与三色状态**/监控镜像与状态机/上屏 diff/翻译 think 清洗/更新版本比较/截图历史过期与标注/日历损坏档自愈/**MCP 代办五工具**/MCP 入参校验/默认文件名/路径出口/预置 JSON 纯函数/**托管三件套注入与开关同步**/托管任务升级/**全盘秒搜四用例（T-093：查询解析/索引快照往返/纯匹配/MCP 工具）**等，全清单见 tests/domain_tests.cpp 用例名；**跑前先查 GetAsyncKeyState 无 Ctrl/Alt 残留**，见 P-046）
  - 运行：`build/Release/GoodyBox.exe`
  - 性能基线：`python scripts/perf_baseline.py`（启动耗时+内存采样，追加 temp_scripts/out/perf_baseline.jsonl；发版前跑一次对照历史）
  - 打包：`"D:\Inno Setup 6\ISCC.exe" packaging\GoodyBox.iss`（ISCC 6.7.3；输出 `dist/GoodyBox-Setup-<版本>.exe`）
  - Python 环境：项目根 `.venv`（Python 3.12，uv 管理；C 机（现托管机）Git Bash 的 uv/cmake 已在 PATH，python 用 `uv run`；11-30 旧机记录 Git Bash 无全局 python，兜底绝对路径 `D:\CMake\bin`、`D:\uv` 或临时 PATH）
  - UI 实拍冒烟脚本：`temp_scripts/script_ui_review_20261101.py`（模拟 F1 + 拖选区 + ESC，存 out/*.png）
- **当前状态**：远程 = `cyling250/goodybox`（2026-11-30 改名收尾接线，master+8 tags 已推；旧仓 cyling250/poptools 已删，**v0.6.0 Release 随之消失、新仓暂无 Release**——UpdateChecker 指向新仓，0.5.1 装机用户收不到更新提示，重出包待用户决策）；T-078 M2 安装器编排已被 T-083 应用内安装向导替代（不再做）；**/optimize 全域优化已提交**（T-082，10 批，f5c47de；界面改动与两条异步路径待真机验证；台账 [docs/optimization/ledger.md](../optimization/ledger.md)）；**架构改造 Phase 1+2 已落地**（T-084/T-085，2026-11-30：计划评审修订 5bcdf7e + T-083 免验收 ff6f490 + 31ff32c/8700898/345c863/dd4f816；Phase 3 bundle 化待动工条件）；**T-088~T-093 已全部提交且本机已拉取**（2026-12-01，日历代办/AI 自动化/排版修/全盘秒搜，旧机产出，ctest 89 全绿）；**本机（C 机）build/Release 系 40381ad 全新重建产物（2026-12-01，不含代办与秒搜）**，待用户退出进程后重链（旧机 build/Release 已带 T-088~T-091，其重链与 dev 实例均发生在旧机）；无 CI；OCR 引擎缺失时不阻断构建（运行时提示不可用）；诊断探针已门控（`POPTOOLS_PROBE=1` 才装配）

## 历史任务

> 按任务组织（不是按对话），最新的在最上面。编号从 T-001 递增，永不复用。
> 注：本节由 git 提交历史（2026-08-06 ~ 2026-08-24，共 19 个提交）在交接文档首次创建时整理而成。
> 维护智能体：Agent_20261117004800

### T-100 代办编辑下沉输入区 + 输入区两行改版 + 设置导航滚动条根修
- **执行智能体**：Agent_20261201201000
- **结果**：✅ 用户批注三项：①卡片只能建不能改——卡片只读化 + 右上 ✏ 编辑钮
  （× 左邻）：点击回填标题/简介/时间到输入区（placeholder 转「正在编辑」+ 卡片
  accent 描边），回车保存 = 同 id 原位替换（保序保勾选，时间变更才复位 notified，
  等效删旧写新；AI 代决——用户原话「删除原有的待办」以原位更新落实，位置与完成
  态不丢），Esc 取消（标题/简介控件与面板级三路），编辑行被删/滑走自动退编辑态；
  ②输入区两行化——第一行标题（maxLength=10 硬限，与 AI 口径一致）+ 全天/定时 +
  时分，第二行简介固定 4 行滚动块（DescEditor 类转正为输入区构件，浮层编辑器
  openDescEditor/commitDescEditor 全链摘除，卡片简介区只读展示）；标题行与简介行
  回车都确认、Shift+Enter 换行；面板 420→520（输入区 kInputBlockH=144）；③设置
  页导航滚动条根修——nav QListWidget 只拿 sizeHint（~250px）而 QSS 条目实际
  ~360px：`addWidget(m_nav,1)` 吃满纵向 + 纵向滚动条 AlwaysOff（7 固定分类永不
  需滚）。附带：T-099 target 升级同步清空 involvedSessionIds + 三个钉死旧会话
  文件层清理（桌面端 API 有 session_delete 但 UI 只露归档，用户批注不会删——
  宿主目录会话本体 + projcache + involved 引用三处全清）。ctest 全绿；双目标
  重链 20:05 拉起，活档 involved 全空验证
- **相关坑**：— ｜ 需求：对话批注（无独立需求单）｜ 本条自足

### T-099 托管任务投递目标修正：new_once → new（每次投递新建会话）+ 三 prompt 新版 + P-093 断链修复
- **执行智能体**：Agent_20261201194000
- **结果**：✅ 用户查证「执行位置仍是当前关联会话」——读桌面端 app.asar schema 证实 new_once
  语义为「仅首次新建后复用」（T-098 误用，三任务首跑即被桌面端钉死单会话）。修正：注入 target
  改 `new` + `create.cwd` 关联 PopTools 默认工作区（injectManagedTask / injectDailyDigestSchedule
  两处）；三个 upgrade 函数加 target 托管升级（new_once / 钉死 session → new；prompt 逐字认托管
  身份，用户改造不动）；prompt 推进 日报 v6 / 月报 v3 / 待办 v4（撤 step-0 补丁——投递天然落在
  新会话，「跑完删除本会话」保留）；待办版本链补录 T-089 真实原始种子（P-093 断链——本机活档停
  在该版从未升级，本次一并带到 v4）。DeepSeek-flash 无需改：cordis.patch.yml agent-default-model
  已钉死 deepseek-flash，调度新会话继承桌面端默认。ctest 全绿（注入/升级/待办三测试加 target
  断言）；双目标重链 19:41 拉起，schedule.json 三任务 19:40 验证已同步为 new
- **相关坑**：P-093 ｜ 需求：对话查证（无独立需求单）｜ 本条自足

### T-098 简介编辑改版 + 三托管任务会话语义 + 更新能力盘点（用户三项）
- **执行智能体**：Agent_20261130222645
- **结果**：✅ 代办简介编辑改版——固定 4 行滚动文本块（不再随内容长高撑卡片），回车=保存、
  Shift+Enter=换行、自动换行常开，提示语「请输入任务简介，按下Shift+Enter换行」；三条托管
  prompt 版本化升级：日报 v5 / 待办 v3 / 月报 v2——任务开始**新建空白会话并关联 PopTools
  默认工作区**，完成后**删除会话**（压常驻上下文）；月报任务补上版本化升级机制
  upgradeManagedMonthlyProbe（原无升级链路）。更新能力盘点：本体自动更新 ✅（T-077/080，
  Releases 检索+安装器直链静默装）；DSH 首装 ✅（T-083 feed+校验+静默装）、已装更新由官方
  桌面端自更新负责（我们不强更防与其自更新打架）。GoodyBox.exe 重链 16:49 上线拉起
  （mcp_server 源码未动无需重链）；ctest 93 全绿；追加：设置窗口尺寸随主屏自适应
  （固定 920×660 → 按可用区域放宽至 ~1120×880，150% DPI 长页面不再频繁出滚动条，
  小屏维持设计尺寸），17:14 重链拉起
- **相关坑**：P-092 ｜ 需求：对话三项（无独立需求单）｜ 细档：[handover/t093_全盘秒搜.md](handover/t093_全盘秒搜.md)（秒搜相关）/本条自足

### T-097 设置页热键卡片 + 全组合最高优先级 + 秒搜入口收编（用户批注链）
- **执行智能体**：Agent_20261130222645
- **结果**：✅ 设置页新增「快捷键」页——五键（截图/贴图/划词/桌面端/秒搜）录入式改键：
  点按钮按新组合即时重绑（GlobalHotKey::rebindKey 注销→注册，失败自动回滚旧键位），
  冲突/占用就地红字，持久化 hotkey/* 键 + 「恢复默认」一键还原；AppServices::registerHotKey
  带 name 返 id + rebindHotKey 按名重绑（回调按 id 路由不受影响），五模块改读 Settings；
  **优先级钩子从仅裸键放开到全组合键**（用户指示非系统级热键顶满用户态——vk 命中且修饰键
  实时态严格相等即吞键，Win+L 等系统保留键由系统先处置天然不抢，RegisterHotKey 兜底）；
  默认键位改版：划词 Ctrl+T、秒搜 Ctrl+Q（探测全局未占用；原 Ctrl+Alt+Shift+X/Alt+Q 退役）；
  秒搜托盘项撤除（入口仅热键）+ 设置页「全盘秒搜」组（索引状态/重建索引/快照目录，
  SearchEngine::requestRebuildAll 清快照重扫）。双目标重链 15:43 上线拉起；ctest 93 全绿（92+1）
- **相关坑**：P-084（交付前 git log 复核，编号对齐远程终定 T-097——远程已用至 T-096）｜
  需求：批注对话（无独立需求单）｜ 细档：[handover/t093_全盘秒搜.md](handover/t093_全盘秒搜.md)

### T-095 代办卡片化 + 三效果（标题/简介 + accordion + drag-reorder + swipe-dismiss）
- **执行智能体**：Agent_20261201111830
- **结果**：✅ CalendarTaskItem 增 title/description（Title/Desc 键缺省不写出，旧档无损；displayTitle 空 title 回退 text 唯一口径）；CalendarTodoPanel 卡片化重绘——圆角卡+`::` 把手+标题行胶囊，点标题 300ms ease-in-out 实测高度展开/收起（收起播完才摘键、动画中再点掉头），把手拖拽让位 200ms cubic-bezier(0.2,0,0,1)/抬起 1.04/落手 reorderRows 一次性重排同帧清位移（键盘 ↑↓/空格等价），卡体横滑 40% 项宽或快甩（0.5px/ms+40px）飞出（项宽+40px、透明度 0）→ 高度收 0（260×0.8）→ 才删数据、点 × 与右键删除同款动画，简介展开后行内编辑失焦即落盘；减少动态（Win32 SPI_GETCLIENTAREAANIMATION）全直达、QAccessible 播报；间距写行自身外距（删项不跳）。格子渲染画 displayTitle；MCP todo_add/edit 增 title/desc（text 旧参兼容，新条目 title/text 同值）、todo_list 回显；AGENTS.md 基线与待办 prompt v1→v2（25 字→标题 ≤10 字+desc 简介，todoPromptVersions 版本化 + upgradeManagedTodoTask 原位升级，用户改造不动）。build-check 全新构建 0 编译警告，ctest 92 槽全绿（89+3：存储卡片字段往返/MCP 卡片字段/待办 prompt 升级）
- **相关坑**：P-091 ｜ 需求单 requirements/20261201-todo-cards-effects.md（提问轮用户跳过，三项按推荐代决）｜ 动效三效果真机观感待用户验证（见当前任务）

### T-096 大模型 API 全局唯一口径收口（用户裁定「全局用一个 API」）
- **执行智能体**：Agent_20261201111830
- **结果**：✅ 查证结论：翻译默认即 DeepSeek（api.deepseek.com/v1 + deepseek-v4-flash + OpenAI 兼容）且全仓活 Key 槽唯一（translate/apiKey，翻译/划词/截图翻译共用）；dsh 桌面端走自家账号登录（~/.dsh 平台 token）不消费 API Key，旧 [dsh] apiKey 槽 T-078 起零读取方。改动：设置页组名「翻译 API」→「大模型 API（全局唯一）」+ Key 卡共用文案；Settings.h 死槽注释清除断代。build-check 0 警告；build/Release 14:21 重链（0 错 0 警）并拉起 PID 7268
- **相关坑**：— ｜ 用户待办：设置页粘贴一次 DeepSeek sk- Key（本机 ini 新建无 Key）

### T-093 全盘文件秒搜（Everything 式：$MFT 直读 + USN 增量 + 快照 + Alt+Q + MCP）
- **执行智能体**：Agent_20261130222645
- **结果**：✅ core/search 五件（FileIndex/SearchQuery/UsnJournal/SearchEngine/SnapshotSearcher）+
  Spotlight 迷你框 + MCP poptools_search_files（31 件）；开源 fastfind/WinShun（MIT）移植；真机：
  G 盘 $MFT 直读全速 20s/357MB，C/D/E/F 卷句柄非管理员被拒→目录游走兼容模式（五卷快照
  11:42~11:49 全落盘）；批注追加：保活看门狗只认安装位实例 + GoodyBox 退出连带收口自家
  桌面端/mcp-server（DshProvision::shutdownOurDesktop，路径认亲防误杀自装副本）；双目标重链
  上线（11:57）+ 推送 40381ad..4579af8；ctest 89 全绿（85+4）
- **相关坑**：P-083、P-084 ｜ 需求单：[requirements/20261130-everything全局搜索.md](../../requirements/20261130-everything全局搜索.md) ｜ 细档：[handover/t093_全盘秒搜.md](handover/t093_全盘秒搜.md)

### T-094 E 盘全新重建（旧根退场 → fresh clone + Release 重建；原记账 T-088，与旧机代办 T-088 撞号，合并结算重编）
- **执行智能体**：Agent_20261201022600
- **结果**：✅ 删 E:\poptools 旧克隆（工作树先前已被清，仅剩 .git+temp_scripts）→ fresh clone cyling250/goodybox → install_qt/install_rapidocr 重下 tools（qt 379MB / rapidocr 53MB，含 4 套未用 rec 裁剪）→ VS2026 x64 Release 重建：GoodyBox.exe + goodybox_mcp_server.exe + PopToolsCalendarHook.dll + Qt/VC 运行库全部署，0 编译警告（仅 Qt EXEC 翻译部署提示 ×2，非编译）；ctest 未跑；T-086 遗留「本地根目录改名」待办随旧根删除落地
- **相关坑**：P-088/P-089 ｜ 需求单 requirements/20261201-e-drive-rebuild.md

### T-091 代办排版三修（面板换行+滚动条 / 格子换行+省略号 / 25 汉字硬约束）
- **执行智能体**：Agent_20261130230500
- **结果**：✅ 面板变高行——条目自动换行无省略（wrapLines 按文本测量，行高随行数涨）+ 右缘滚动条（滑块拖拽/轨道跳位/滚轮）；桌面格子条目换行（每条最多 2 行）放不下以「…」省略号收尾；AI 硬约束三处口径（AGENTS.md 基线/待办自动管理 prompt/poptools_todo_add+edit 工具描述）：**每条代办严格 ≤25 个汉字**，超长先归纳压缩再写入；build-check 0 警告 ctest 85 全绿；**build/Release 未重链**（运行中实例持锁，待退出重链——重链重启同时刷新用户托管 AGENTS.md 使 25 字约束生效）
- **相关坑**：— ｜ MSVC 坑当场修：QFontMetrics::boundingRect 只收 QRect、Qt::TextWordWrap 是 TextFlag 需包回 Qt::Alignment

### T-090 代办输入行拆分 + T-088/T-089 全量重链上线
- **执行智能体**：Agent_20261130230500
- **结果**：✅ 输入行拆分（用户截图批注）：可拖入文本/文件的输入框（DropLineEdit：文本拖入=新代办、文件拖入取文件名）+「全天/定时」切换钮 + 只选时分的定时器（QTimeEdit HH:mm，定时态预填当前时分）；「HH:mm 事项」速记撤除（时间只来自选择器）；build/Release 全量重链（T-088/T-089/保活/输入行），实机验证：三件套已入桌面端任务表（记录 0 * * * * / 月报 0 4 * * * / 待办 0 * * * * 全 active）+ 保活看门狗开机即拉起桌面端；ctest 85 全绿
- **相关坑**：— ｜ 实机验证截图与遗留项见当前任务块

### T-089 AI 自动化记录与待办管理（三件套调度 + 三色代办 + 桌面端保活）
- **执行智能体**：Agent_20261130230500
- **结果**：✅ 记录任务 prompt v4（全天每小时、只做本日记录、空数据跳过、月报步骤撤除，v3→v4 升级连带表达式 0 9-21→0 *）；新增月报探查（每天 4:00，只记本日之前）与待办自动管理（每小时增删改查，设置页开关默认开、切换即同步 schedule.json）两任务；AGENTS.md 基线更新；代办三色（白等待/绿完成/红超时，完成态优先——往日完成绿未完成红）；**批注追加桌面端保活**（随启动拉起 + 60s 看门狗，开关默认开）；build-check 0 警告 ctest 85 全绿（83+2）
- **相关坑**：P-083 ｜ 需求单：[requirements/20261130-ai-automation-todo.md](../../requirements/20261130-ai-automation-todo.md)（三题裁决：全天跑+空自动停、往日完成绿未完成红、默认开；批注追问保活）｜ build/Release 未重链（清单在当前任务）

### T-088 桌面日历代办系统（双击弹窗改代办 + 提前量提醒 + AGENT 接口）
- **执行智能体**：Agent_20261130230500
- **结果**：✅ CalendarTodoPanel/TodoAlertDialog/TodoScheduler 三新件落码，CalendarEventEditor 退役；CalendarTaskItem 增 Id/Remind/Notified（旧档无损兼容）；MCP 增 poptools_todo_list/add/complete/delete/edit 五件（25→30）+ calendar_settings 透传 remind_lead_minutes；设置页「代办提醒」卡 + CalendarSettings.remindLeadMinutes（默认 15，0=不提醒，上限 720）；build-check 旁路 0 编译警告 ctest 83 用例全绿（80+3 新槽）+ MCP stdio 冒烟 8 步全过（LOCALAPPDATA 隔离数据根）
- **相关坑**：P-083 ｜ 需求单：[requirements/20261130-calendar-todo.md](../../requirements/20261130-calendar-todo.md)（四题全按推荐拍板 + 落地补遗）｜ build/Release 未重链待真机验证（见当前任务）

### T-087 删悬浮球 + DSH 热键收简 Ctrl+G（用户裁定）
- **执行智能体**：Agent_20261130202200
- **结果**：✅ 球三件+DesktopStack Z 序协调器+心跳消费链（ExternalSyncWatcher 信号段）+设置卡+五个球用例（-193 行测试）全删；热键 Ctrl+Alt+G→Ctrl+G 固定常量（无自定义 UI，ini 遗留 hotkey* 键不读；全局探测无占用）；mcp.heartbeat 写入与 goody_vk 字段保留（协议身份）；编译 0 警告 ctest 绿（85→80 用例）；GoodyBox.exe 重链待旧进程托盘退出
- **相关坑**：— ｜ 用户批注：「悬浮球没啥用，就是一个DSH入口」→ 删球留热键；心跳光效一并放弃（选项裁决）

### T-086 品牌改名 PopTools → GoodyBox（全套品牌 + 数据身份钉住）
- **执行智能体**：Agent_20261130172614
- **结果**：✅ 提交 60b8e40——exe GoodyBox.exe / goodybox_mcp_server.exe、GoodyBox.iss+GoodyBox-Setup-*（AppId 沿用旧 GUID）、托盘/关于/通知/设置页/工具描述/崩溃产物/截图默认名/README；UpdateChecker → cyling250/goodybox；托管标记新旧兼容（旧标记仍识别为托管）；cron prompt 升 v3（v1/v2 基准逐字节保留）；patch 正则兼容新旧 server 名（实机 cordis.patch.yml 已自动刷到新 exe）；远程 origin 已移除。0 警告 ctest 85 槽全绿；实机 dsh 向导装好自启
- **相关坑**：P-082 ｜ 用户待办：GitHub 删 cyling250/poptools 建 cyling250/goodybox；本地根目录 F:\poptools 改名

### T-085 Phase 2 月报滚动更新（P2-1~P2-3）
- **执行智能体**：Agent_20261130172614
- **结果**：✅ 提交 dd4f816——日报 cron prompt v2（追加月报滚动规则：月末窗口≥28 日或月报落后超 7 天时滚动并入当月月报）；托管任务**版本化逐字比对**升级（旧版→原位升级且 status/历史/触发配置不动；用户改造/最新版/已删不动）；AGENTS.md 人格基线同步月报规则（托管刷新既有链路，下次 PopTools 启动即刷新用户托管文件）；prompt 版本序列常量化；0 警告 ctest 85 槽全绿
- **相关坑**：P-081 ｜ 计划：[docs/design/20261130-architecture-refactor-plan.md](../design/20261130-architecture-refactor-plan.md) §Phase 2

### T-084 架构改造计划评审 + Phase 1 落地（P1-1~P1-4）
- **执行智能体**：Agent_20261130172614
- **结果**：✅ 计划三路代码取证评审、七条意见并入并经用户采纳（5bcdf7e）；Phase 1 全落地——P1-1 路径单一出口 31ff32c（20 文件收口、收口不改值）、P1-2 DshProvision 拆分 + P1-3 预置 JSON 纯函数三用例 8700898、P1-4 README/handover 同步；build-check 旁路 0 警告 ctest 84 槽全绿
- **相关坑**：P-081 ｜ 计划全文：[docs/design/20261130-architecture-refactor-plan.md](../design/20261130-architecture-refactor-plan.md)（Phase 2/3 待开工条件见其内）

### T-083 dsh 桌面端安装向导 + 三预置（含日报 cron）
- **执行智能体**：Agent_20261128115200（落码）／ Agent_20261130172614（提交结算）
- **结果**：✅ 提交 ff6f490——DshDesktopSetupService（官方 feed 解析/断点续传/SHA-512 校验静默装）+ DshSetupWizard + openChat 接线替换旧提示框；DshModule 增工作区注册/日报 cron/人格基线三预置与摘要落盘监听；构建 0 警告 ctest 绿；用户免真机验收放行（2026-11-30 批注）
- **相关坑**：P-081 ｜ 需求单：[requirements/20261130-dsh-desktop-setup-wizard.md](../../requirements/20261130-dsh-desktop-setup-wizard.md)

> 更早：T-078~T-082 → [handover/archive/tasks-078-082.md](handover/archive/tasks-078-082.md)
> ｜ T-077~T-077c → [handover/archive/tasks-077.md](handover/archive/tasks-077.md)
> ｜ T-075~T-076 → [handover/archive/tasks-075-076.md](handover/archive/tasks-075-076.md)
> ｜ T-066~T-073 → [handover/archive/tasks-066-073.md](handover/archive/tasks-066-073.md)
> ｜ T-059~T-065 → [handover/archive/tasks-059-065.md](handover/archive/tasks-059-065.md)
> ｜ T-001~T-020 → [handover/archive/tasks-001-020.md](handover/archive/tasks-001-020.md) ｜ T-021~T-036 → [handover/archive/tasks-021-036.md](handover/archive/tasks-021-036.md) ｜ T-037~T-040 → [handover/archive/tasks-037-040.md](handover/archive/tasks-037-040.md) ｜ T-041~T-046 → [handover/archive/tasks-041-046.md](handover/archive/tasks-041-046.md) ｜ T-047~T-058 → [handover/archive/tasks-047-058.md](handover/archive/tasks-047-058.md)

## 当前任务

**在途一：T-074 DeepSeek Harness 全量照搬（M0-M3 全部落码，待用户真机验收）**
- 验收手册 docs/20261122-t074-m3-acceptance.md 七项，待用户按步验收后结算（窗口形态以 T-078 后为准：唤起官方桌面端）；进度块全文 → [handover/archive/current-t074-progress-20261121-22.md](handover/archive/current-t074-progress-20261121-22.md) ｜ 相关坑：P-072/P-073/P-074/P-075

**在途二：~~T-078 M2 安装器编排~~ 已由 T-083 应用内安装向导替代（2026-11-30 结算，不再做）**
- iss 注释「本安装器不联网，桌面端改由 PopTools 应用内安装向导按需下载静默装」落字；悬浮球新形态用户另议；细档 [handover/t078_dsh_desktop_migration.md](handover/t078_dsh_desktop_migration.md)

**真机验证（T-100 + T-099 + T-098 + T-097 + T-093 已重链上线 ✅ 2026-12-01 20:05：代办卡片只读化 + ✏ 回填编辑 + 输入区两行（标题 ≤10 字/简介 4 行）/设置导航滚动条根修/托管任务每次投递新建会话（target=new+默认工作区+跑完删会话，三钉死旧会话已清理）/双目标带热键设置页/全组合最高优先级钩子/Ctrl+T·Ctrl+Q 新默认/秒搜托盘撤项+设置组，新实例运行中、保活看门狗拉回桌面端 ✅、五卷快照全载 ✅；剩余交互验证交用户日常使用）**
- **已实机确认**：五卷快照（C 114MB/D 83MB/E 57MB/F 38MB 兼容模式 + G 357MB 全速）11:42~11:49
  落盘、新实例全载；G 盘 USN 实时增量实证（快照多次自动更新）；退出连带收口 ✅（安装位路径
  认亲收 dsh+mcp_server）；Ctrl+T/Ctrl+Q 全局占用探测 ✅ 未占用
- **待用户逐项**：①Ctrl+Q 任意前台程序下唤起秒搜迷你框；②搜 C/D/E/F 文件名回车打开、
  Shift/Ctrl+回车定位目录；③`path:`/`ext:`/`size:` 语法与中文命中；④重启 GoodyBox 快照秒加载；
  ⑤设置→快捷键：改任一键即时生效，故意撞占用组合验证拒绝+回滚；⑥「恢复默认键位」还原
  （Ctrl+T 划词 / Ctrl+Q 秒搜）；⑦浏览器里按 Ctrl+T 应弹划词而非新标签（全组合最高优先级）；
  ⑧托盘菜单无「全局文件搜索」项；⑨设置→全盘秒搜：刷新状态/重建索引/打开快照目录；⑩下次
  托盘退出观察 dsh+mcp_server 一并退出（连退语义）；⑪dsh 对话里让 AI 用 poptools_search_files
  搜全盘文件；⑫**代办卡片展开简介**：回车保存不换行、Shift+Enter 换行、超 4 行块内滚动、
  灰色提示语正确；⑬**三条定时任务**（下个整点/4:00）：应新建会话关联 PopTools 默认工作区执行、
  跑完删除该会话（harness 对会话指令的遵从度观察，不遵从反馈给我）；⑭兼容模式卷的改名/新建
  要等快照重建才可见（已知限制非缺陷）
- Phase 1/删球/T-088~T-096 验证项不变
- Phase 1/删球/T-088~T-092 验证项不变

**待开工：Phase 3 dsh bundle 化（动工条件未齐：P1/P2 代码已落地 ✅ + core 真机稳定一周（未满）+ 用户批准（未批））**
- P3-1 PoC 先行（activity_daily 单工具）；计划：[docs/design/20261130-architecture-refactor-plan.md](../design/20261130-architecture-refactor-plan.md) §Phase 3。Phase 2 已随 T-085 落地（dd4f816），用户侧下次 PopTools 启动会看到：日报任务 prompt 自动原位升级 v2 + AGENTS.md 托管基线刷新（均无需操作）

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

**移交备忘**：①API Key：**本机（C 机）当前无 PopTools.ini**——11-30 由 D:\PopTools\PopTools.ini 原样复制保全的那份 ini 留在旧机，未随 T-088 fresh clone 迁来；翻译功能需在设置页重填 API Key（或从旧机拷 ini，未读内容口径不变）；红线不变（不入仓库、不许读取外传）；②重建前杀 GoodyBox.exe（旧名 PopTools.exe 同杀）+ RapidOCR-json.exe；③崩溃自诊日志在 build/Release/crash/（产物名 GoodyBox-*.dmp/.log）；④本机屏幕 150% DPI（物理=逻辑×1.5）；⑤跑 ctest 前 GetAsyncKeyState 自检无 Ctrl/Alt 残留（历史夜间实验曾泄漏修饰键卡下，见 P-046）；⑥桌面日历与 rlqd 复刻版/原版 DesktopCal 不可同时运行（都子类化同两个桌面窗口）；⑦**改名后的数据身份 pin 清单（T-086，勿"顺手统一"）**：QStandardPaths org/app=PopTools（数据根 %LOCALAPPDATA%\PopTools\PopTools）、PopTools.ini、tempPopTools、MCP 工具前缀 poptools_*、serverInfo "poptools"、窗口类名/mutex/共享段/hook DLL（PopToolsCalendarHook*）、CMake 中间库目标 poptools_*、命名空间 poptools、自启注册表键名 "PopTools"、dsh-setup 旧 zip 名——全部是数据/协议/运行时身份，改名换值=数据搬家或断链。安装版已于 2026-11-30 应用户要求卸载（unins000 静默卸 + 悬空自启键删除 + ini/tempPopTools 残留清理，D:\PopTools 全清）；现仅存开发实例 build/Release/GoodyBox.exe，自启如需在设置页重开（写同名 Run 键 PopTools）。桌面端 host 家 = `~/.dsh`（Paths::dshHome，patch 在 ~/.dsh/profiles/desktop/cordis.patch.yml）；%LOCALAPPDATA%\PopTools\PopTools\dsh 是成文/种子数据（digestDir）——**别按 P-073 时代的 dsh-home 口径去 %LOCALAPPDATA% 找 patch**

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
| 7 | **截图历史面板** | 最近 N 张截图托盘面板，回看/重贴/复制；PinWindow 落盘 tempPopTools 已是天然素材 | PinWindow 落盘 | M |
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

### P-082 安装向导 286MB 下载整包完成仍报「下载失败（HTTP %2）」
- **关联任务**：T-083 ｜ 记录智能体：Agent_20261130172614
- **现象**：向导下载到整包大小后弹失败，文案带字面量 %2；.part 286MB SHA-512 与官方一致（字节无损）
- **原因**：①.arg(QString,int) 重载落到 fieldWidth 形参，%2 未被替换；②COS 的 h2 连接在收尾瞬间抛传输错（Qt 判失败但字节已齐）；③满尺寸 Range 会被 416 拒
- **解决**：a9d6ee6 三修（显式 QString::number／字节已齐按完成进校验／.part 满尺寸快进＋下载禁 h2）。教训：**网络层报错先量落盘字节再定失败**；.arg 第二参传 int 是重载陷阱

### P-081 官方桌面端运行中锁 mcp_server exe：P-075 的清 sidecar 解法不可用
- **关联任务**：T-084 ｜ 记录智能体：Agent_20261130172614
- **现象**：Phase 1 增量构建 LNK1104（build/Release/poptools_mcp_server.exe 被占）；tasklist 见 DeepSeek Harness.exe ×5 常驻——用户正开着官方桌面端
- **原因**：dsh 桌面端 mcp-manager eager respawn 持有 server exe（P-075 同机理）；但 P-075 的「连 sidecar 一起杀」此刻等于杀用户正在用的桌面端，不可取
- **解决**：旁路构建目录 build-check 全量验证＋ctest，不碰 build/Release；真要重建 build/Release 须等 dsh 关闭。教训：**验证产物与运行产物分离，别为构建动用户会话**

### P-080 强杀宿主后 explorer 孤儿钩子 DLL 延迟 fail-fast → 桌面闪退
- **关联任务**：T-080、T-079 ｜ 记录智能体：Agent_20261129201800
- **现象**：20:28:51 explorer 崩溃重启（c0000409 ntdll fail-fast，任务栏/桌面消失秒回），
  时点=PopTools 被 taskkill /F 后 11 分钟（钩子 DLL 成孤儿仍子类化两个桌面窗口）；
  同日 19:23:10 已有一次 c0000005 于 PopToolsCalendarHook.dll_unloaded（卸载后代码被执行）
- **原因**：钩子 DLL 生命周期只有「正常 StopDock」一条优雅路径，宿主强杀/崩溃后的
  孤儿态无自检与停机协议，驻留代码/子类化状态悬空（T-079 只根修了宿主侧重建拓扑）
- **解决**：缓解=构建/强杀场景先走托盘优雅退出；根修列 T-081 候修（宿主死亡自检+
  撤子类化+孤儿自卸载）。教训：**注入式 DLL 的停机协议必须覆盖宿主暴毙分支**
### P-078 安装包夹带开发残留：PopTools.ini（含 API Key）/80MB webview2-data/PDB/转储全进包
- **关联任务**：T-080 ｜ 记录智能体：Agent_20261129201800
- **现象**：首编 0.6.0 包夹带本机 PopTools.ini（API Key，红线险情）、80MB webview2-data
  缓存、crash 转储、*.pdb、调试日志、退役 dsh_poc.exe；11-22 本地 0.5.1 包 94MB vs
  发布版 56MB，夹带已潜伏多日无人察觉
- **原因**：iss [Files] 仅排除 domain_tests，打包源 build/Release 与运行时用户数据
  同目录（运行即写 ini/缓存/转储），且发版流程从不核验压缩清单
- **解决**：Excludes 收口（ini/webview2-data/tempPopTools/crash/*.pdb/*.exp/*.lib/
  *.log/dbg_run.txt/t_out.txt/dsh_poc.exe）+ 发版必 grep ISCC 日志核验。教训：**含密钥
  文件与打包源同目录时，排除清单是红线不是优化项**
### P-079 iss Excludes 分号分隔整体静默失效：清单被解析成单一坏模式
- **关联任务**：T-080 ｜ 记录智能体：Agent_20261129201800
- **现象**：分号分隔的排除清单写入后零告警，包体不减反增 98.6MB，连历史生效的
  poptools_domain_tests.exe 排除也一并失灵
- **原因**：Inno 6 Excludes 以**逗号**分隔；分号列表整体被当作一个含分号的字面模式，
  匹配不到任何文件且不报错
- **解决**：改逗号分隔后 98.6MB→55.3MB，压缩清单 377→51 行全为运行时。教训：**排除
  清单改动必须核验 ISCC「Compressing」行数与内容，编译成功不等于排除生效**
### P-076 命名共享段增长重建静默拿旧段，看门狗双条件短路 → 换屏日历永久消失
- **关联任务**：T-079 ｜ 记录智能体：Agent_20261129190500
- **现象**：运行中换显示器（1920×1080→2560×1600）后日历消失 2.5 天；DLL 日志只见
  一条 `AlphaBlend failed 87`，无重试无告警
- **原因**：命名段尺寸由首个创建者固定而 explorer 侧 DLL 长期持有映射——宿主
  create() 更大尺寸静默拿到旧段，帧 1 DIB 越出段尾失败；看门狗先改 m_screen 再
  create，失败后 `vdesk != m_screen` 与 `m_canvas.isValid()` 双双为假，拓扑分支
  永久短路
- **解决**：create 成功才更新 m_screen；失败 StopDock 请 explorer 释放旧段，下轮
  看门狗自动重试，成功后 startDock 重挂（与 startDuty 的 BUG-02 舞步同源收敛）。
  教训：**跨进程命名段的 resize 永远走「对方释放→重建→重挂」三步**；自愈分支的
  触发条件严禁在尝试前先被自己改掉
### P-077 dpr 换算双出口叠加 ×factor²：换屏事件风暴把日历矩形滚成巨型坏矩形
- **关联任务**：T-079 ｜ 记录智能体：Agent_20261129190500
- **现象**：换屏瞬间头部槽矩形漂到 (257,0)-(2560,1600)（应约 (144,0)-(1704,1400)），
  磁盘 settings 未动——运行时漂移
- **原因**：onDprChanged 按 dpr 比率自缩放一遍，clampSettings 的 savedDpr→curDpr
  换算又缩放一遍（每次缩放切换净 ×factor²），换屏风暴多事件叠加滚出坏矩形
- **解决**：删 onDprChanged 内自缩放，矩形换算收敛 clampSettings 唯一出口（savedDpr
  语义不变）。教训：**同一换算语义只留一个出口**；"两条链线性无关、次序无关"的
  设计声明要在代码里核实，别只写在注释里
### P-074 box_catalog_get 悬垂 UAF：range-for 内联遍历临时对象，读到堆碎片乱码
- **关联任务**：T-074 ｜ 记录智能体：Agent_20261122011419
- **现象**：MCP box_catalog_get 的 dir/name 非确定性乱码（UTF-16 字节错位重读、
  正确片段与垃圾交错、混入 0x10/0x24 长度前缀），同一 JSON 里 name/dir 一个对一个错
- **原因**：`for (… : BoxCatalog::load().boxes())`——临时 BoxCatalog 在 range-init
  全表达式末尾析构，boxes() 返回成员引用悬垂（C++23 P2718R0 前经典陷阱）；主程序
  BoxModule 具名变量承接故从未发病，domain_tests override 目录未踩中
- **解决**：具名变量承接（a6e2a59），5/5 复测全对。教训：**成员引用 getter 的
  临时对象内联 range-for 一律禁止**；诡异乱码先怀疑内存再怀疑编码（文件 od 完好
  + 乱码码点反推出 id 的 UTF-16 字节是定位决定性线索）

### P-075 强杀 PopTools 后 dsh sidecar 孤儿：mcp-manager respawn 致 exe 占用，链接 LNK1104
- **关联任务**：T-074 ｜ 记录智能体：Agent_20261122011419
- **现象**：taskkill 杀 poptools_mcp_server 后立刻被重新拉起（PID 变化），
  增量构建 LNK1104 无法写 exe，连杀无效
- **原因**：强杀 PopTools（taskkill /F）不给清理机会，dsh sidecar（node
  bin.js web）存活且其 mcp-manager stdio eager 持续 respawn mcp_server 子进程
- **解决**：先杀 sidecar（PowerShell 查 node 命令行认准 tools\dsh 那个，勿误杀
  Zotero 等其他 node）再杀 mcp_server。教训：**重建 mcp_server 前先清 dsh
  sidecar**；「杀不死子进程」= 有父在 respawn，向上找根源

### P-073 dsh-home 双层路径漏算：调试配置写错家 → MCP 配置「不生效」假象
- **关联任务**：T-074 ｜ 记录智能体：Agent_20261121184000
- **现象**：MCP patch 写入 %LOCALAPPDATA%/PopTools/dsh-home 后，手动跑 dsh 能 spawn
  服务器、产品链路（PopTools 拉起）始终不 spawn；两实例 settings/describe 结果不一致
- **原因**：P-067 同款——AppLocalDataLocation 是 org/app 双层（PopTools/PopTools），
  产品 DSH_HOME=…/PopTools/PopTools/dsh-home，而调试 home 用了单层
  …/PopTools/dsh-home，两个家互不相通
- **解决**：patch/AGENTS.md 归位产品双层口径；孤儿测试 home 删除。教训：**调试
  dsh-home 相关配置一律先核对产品实例的实际 DSH_HOME（PopTools/PopTools 双层）**，
  别按记忆的单层路径写

### P-072 隐藏期 winId() 预建原生子窗：Qt 永不同步几何/可见性 → WebView2 黑框
- **关联任务**：T-074 ｜ 记录智能体：Agent_20261121184000
- **现象**：常驻窗隐藏期预初始化 WebView2（winId 预建原生子 HWND），弹出后整块黑——
  GetClientRect 恒 100×30（构造默认）、WS_VISIBLE 未设，而 Qt 控件本身已 1080×720
- **原因**：Qt 对"顶层窗可见前经 winId() 提前 native 化的子控件"不回填原生几何/
  可见性（WA_DontCreateNativeAncestors 更是把父链一并跳过）；controller 边界又只在
  创建回调刷一次，显示后无 resize 不刷新
- **解决**：原生初始化整体推迟到首次显示（openWindow/show 后再 initialize——官方
  示例标准路径）+ showEvent 补 applyBounds + controller 显式 put_IsVisible(TRUE)；
  嵌入层加文件级调试日志（%LOCALAPPDATA%/PopTools/webview2_debug.log，稳定后撤）
  + 启动 12s 自动弹窗钩子免鼠标自证后已撤。教训：**嵌原生子窗（WebView2/Chromium）
  必须等顶层可见后再建，隐藏期预热只做进程/网络层**

> 更早热坑：P-054~P-061 → [handover/archive/pits-054-061.md](handover/archive/pits-054-061.md)

> 冷坑索引：P-001~P-020、P-024、P-026~P-027 → [handover/archive/pits-001-028.md](handover/archive/pits-001-028.md) ｜ P-008、P-021~P-023、P-025、P-029、P-031~P-035、P-038、P-039、P-046 → [handover/archive/pits-008-046.md](handover/archive/pits-008-046.md) ｜ P-054~P-061 → [handover/archive/pits-054-061.md](handover/archive/pits-054-061.md) ｜ P-062~P-071 → [handover/archive/pits-062-071.md](handover/archive/pits-062-071.md)

## 修改台账

> 维护智能体：Agent_20261117004800

> 更早台账（2026-11-01 ~ 11-20）→ [handover/archive/ledger-arch.md](handover/archive/ledger-arch.md)

| 时间 | 智能体 | 板块 | 操作 | 摘要 |
|---|---|---|---|---|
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
| 2026-12-01 11:18 | Agent_20261201111830 | 头部 / 当前任务(回归块) / 踩坑记录(P-090) / 台账 / 移交备忘① / 本机(拉起 GoodyBox.exe + 删悬空自启键 PopTools) | T-088 后启动核验：进程稳定、patch 自愈指新根 exe、无崩溃产物；悬空 Run 键（指 E:\poptools 旧根）删除；备忘①/回归块纠正 API Key 口径（本机无 ini 需重填） | 真机验证余项（Ctrl+G/四预置/日报升级）仍待用户 |
| 2026-12-01 02:26 | Agent_20261201022600 | 头部 / 快照(当前状态 build 句/Python 环境行) / 历史任务(T-094) / 当前任务(回归块) / 踩坑记录(P-088/P-089) / 台账 / host(删 E:\poptools、新建 E:\goodybox 克隆+tools+build) / requirements(需求单) | T-094 E 盘全新重建：删旧根→fresh clone→install_qt/install_rapidocr→VS2026 Release 重建 | 0 编译警告，exe/MCP server/钩子 DLL/Qt 运行库全部署；ctest 未跑；真机验证待用户 |
| 2026-11-30 23:55 | Agent_20261130222645 | 头部 / 当前任务(在途三追加兼容模式) / 台账 / core/search(UsnJournal+enumerateByWalk、SearchEngine+degraded 三方法) / 细档 t092(兼容模式+三轮探针) / temp_scripts(探针×3+walk_probe+看门 v2) | T-093 真机排障：C/D/E/F 卷句柄非管理员被拒（疑 BitLocker/策略）→ 目录游走兼容模式（C 盘 62.7 万条 28.8s 实测）；首轮重链已完成（G 盘 $MFT 直读 20s/357MB 快照实证） | ctest 89 全绿；看门 v2 挂起待用户二次退出重链兼容模式补丁 |
| 2026-11-30 22:55 | Agent_20261130222645 | 头部 / 快照(描述/模块清单/modules/core/ui/mcpserver/测试数) / 当前任务(在途三 T-093) / 台账 / core(search 五件新建)/ui(search 新建)/app(SearchModule+组合根+三 CMake)/mcpserver(+1 工具)/paths(+出口)/tests(+4 槽)/requirements 需求单/细档 t092 | T-093 全盘文件秒搜落码：$MFT 直读+USN 增量+快照持久化+Alt+Q 迷你框+MCP search_files；开源 fastfind/WinShun(MIT) 移植；build-check 全链路链接过 | ctest 89 全绿；build/Release 重链看门已挂待用户托盘退出；P-083 复刻改号 T-091→T-093 |
| 2026-11-30 22:25 | Agent_20261130230500 | 头部 / 当前任务(验证块收敛) / 台账 / build/Release 重链 + 本机拉起 GoodyBox+桌面端 + ~/.dsh/AGENTS.md 实机确认 | T-091 收尾：全量重链上线（T-088~T-091），看门狗拉起桌面端 ✅、托管基线 25 字纪律刷新生效 ✅ | ctest 85 全绿；剩余交互验证交用户日常使用 |
| 2026-11-30 22:20 | Agent_20261130230500 | 头部 / 历史任务(T-090) / 当前任务(真机验证块收敛) / 台账 / ui(TodoPanel 输入行三件套) / README(速记撤除) / build/Release 重链 + 本机拉起 GoodyBox+桌面端 / ~/.dsh schedule.json 实机确认 | T-090 结算：输入行拆分（可拖入文本框+全天/定时+时分选择器，速记撤除）；全量重链上线（T-088/T-089/保活/输入行） | schedule 三件套实机 active ✅；看门狗拉起桌面端 ✅；ctest 85 全绿；剩余交互验证待用户 |
| 2026-11-30 22:05 | Agent_20261130230500 | 头部 / 历史任务(T-089 追加保活) / 台账 / Settings(+keepAlive) / DshModule(60s 看门狗+启动拉起+槽) / DshProvision(dshDesktopRunning 公开化) / AppServices(+槽) / 设置页(+保活开关卡) / README(两处) | T-089 批注追加：桌面端保活（随启动拉起+看门狗，用户拍板）——回应"DSH 没启动如何保证工作"；保活是三件套任务可靠执行的前提 | build-check 0 警告 ctest 85 全绿；build/Release 未重链 |
| 2026-11-30 23:58 | Agent_20261130230500 | 头部 / 快照(dsh 流程/测试数) / 历史任务(T-089) / 当前任务(四段真机回归块) / 台账 / core(TodoScheduler+Settings) / ui(色表+格子面板三色+设置页开关) / dsh(Provision 三件套+Module/AppServices 槽) / tests(+2 槽) / README(三处) / requirements 需求单 | T-089 AI 自动化记录与待办管理结算：三件套调度（记录 v4 全天每小时/月报探查 4:00 只记本日之前/待办自动管理每小时·开关默认开）+ 代办三色；build-check 0 警告 ctest 85 全绿 | build/Release 未重链（PID 31284 运行中）；schedule 三件套待下次 GoodyBox 启动写入 |
| 2026-11-30 23:22 | Agent_20261130230500 | 头部 / 快照(当前状态) / 当前任务(真机回归块) / 台账 / build/Release 增量重建 + 本机拉起 dev 实例 | T-088 收尾：用户托盘退出 GoodyBox+dsh 后重链 build/Release（GoodyBox.exe/mcp_server/hook DLL 全带 T-088；首跑遇 C1041 PDB 竞态重跑即过）；GoodyBox.exe PID 31284 运行中 | ctest 83 全绿；待用户真机验证（清单在当前任务块） |
| 2026-11-30 23:12 | Agent_20261130230500 | 头部 / 快照(描述/dsh 流程/core/ui/mcpserver/测试数/当前状态) / 历史任务(T-088) / 当前任务(真机回归块+验证项) / 踩坑记录(P-083) / 台账 / core(TodoScheduler 新建+TaskStore/Settings 兼容字段) / ui(EventEditor 删→TodoPanel+Alert 弹窗新建+Panel 三槽+SettingsDialog 提醒卡) / app(CalendarModule 控制器) / mcpserver(todo 五件+settings 透传) / tests(+3 槽) / README(四处) / requirements 需求单 | T-088 桌面日历代办系统结算：双击改代办列表+提前量置顶提醒窗+MCP 五工具；build-check 旁路验证（P-081 纪律，不碰运行中 build/Release） | 0 编译警告 ctest 83 用例全绿；MCP 冒烟 8 步全过；build/Release 未重链待用户重启 |
| 2026-11-30 21:05 | Agent_20261130202200 | 头部 / 快照(描述/dsh 流程/ui 库/测试数/构建命令) / 历史任务(T-087) / 当前任务(回归块) / 台账 / src 全域删码（球三件+DesktopStack+心跳链+设置卡）/ tests（五用例删）/ README 六处 / DshSetupWizard 文案 | T-087 删悬浮球+热键收简 Ctrl+G（用户批注裁定；AskUserQuestion 两答：Ctrl+G/心跳放弃）；mcp goody_vk 字段保留值改常量 | 编译 0 警告 ctest 绿 80 用例；GoodyBox.exe 重链待进程退出 |
| 2026-11-30 20:42 | Agent_20261130202200 | 移交备忘①⑦ / 头部 / 台账 / 本机（静默卸载 D:\PopTools + 删悬空自启键 + 拉起 dev 实例） | 用户批注裁定：卸载安装版、拉起项目——ini 原样复制保全 API Key（未读内容）；D:\PopTools 全清；GoodyBox.exe 运行验证 + dsh patch 自动指新根目录 exe | 快照/移交备忘同步安装版退场与 dshHome=~/.dsh 口径 |
| 2026-11-30 20:30 | Agent_20261130202200 | 头部 / 快照(29行exe名/44 dist/64 当前状态/移交备忘①⑦) / 当前任务(Phase 1 回归块) / 台账 / README+src 注释(8 处 exe 名漏网) / 远程接线与推送 / build/ 全新重建 | T-086 收尾：origin→cyling250/goodybox 推 master+8 tags；旧仓已删（v0.6.0 Release 随之消失）；build/ 随根目录改名消失后全新重建，首次含 Phase 1/2 | 0 编译警告 ctest 绿；开发实例 ini 待重填 API Key；重出包待用户决策 |
| 2026-11-30 18:40 | Agent_20261130172614 | 头部 / 快照(项目名称/packaging/build/命令/移交备忘⑦) / 历史任务(T-086) / 台账 / 全仓品牌 sweep（CMake/src/iss/scripts/tests/README，31 文件） / packaging 两文件 git mv / git remote 移除 | T-086 品牌改名 PopTools→GoodyBox：exe/iss/文案全套 + 数据身份 pin + 托管标记兼容 + prompt v3，提交 60b8e40 | 0 警告 ctest 85 槽全绿；实机 dsh 已装自启、patch 自动刷新 |
| 2026-11-30 18:05 | Agent_20261130172614 | 头部 / 踩坑记录(P-082) / 台账 / DshDesktopSetupService(三修 a9d6ee6) / 本机(卸载 dsh+重建 build/Release+重启 PopTools) | 向导下载收尾误报三修；.part SHA-512 实证无损；dsh 卸载重装流程交用户向导走 | build 0 警告 ctest 85 槽全绿；AGENTS.md/schedule v2 已实机生效 |
| 2026-11-30 17:50 | Agent_20261130172614 | 头部 / 快照(当前状态/测试数) / 历史任务(T-085) / 当前任务 / 台账 / DshProvision+domain_tests(Phase 2) | T-085 结算：Phase 2 月报滚动更新提交 dd4f816（prompt v2/版本化升级/基线同步） | build-check 0 警告 ctest 85 槽全绿 |
| 2026-11-30 17:30 | Agent_20261130172614 | 头部 / 项目快照 / 历史任务(T-083/T-084) / 当前任务 / 踩坑记录(P-081) / 台账 / README / docs(design 计划七条修订) / requirements / .gitignore / src+tests(P1-1/P1-2/P1-3) | 计划评审（三路取证、七条意见、用户采纳）；T-083 免验收提交 ff6f490；Phase 1 全落地 31ff32c/8700898 + P1-4 文档同步 | build-check 旁路 0 警告 ctest 84 槽全绿；build/Release 待 dsh 关闭后重建 |
| 2026-11-30 14:06 | Agent_20261128115200 | 头部 / 项目快照 / 历史任务(T-082) / 当前任务 / 台账 / 归档 ledger-arch(11-20 两行) / docs(optimization ledger) | T-082 结算：/optimize 10 批提交 f5c47de；在途块移出，遗留项（真机验证、待用户决策 10 项、后置批）留当前任务 | 合并后重建 0 错误 0 编译警告，ctest 79 槽全绿 |
| 2026-11-30 | Agent_20261128115200 | 全文（合并 v0.6.0 后重做压实）/ 头部 / 项目快照 / 当前任务 / 踩坑记录 / 台账 / 归档×4（header-updates-002、tasks-078、pits-062-071 新建，ledger-arch 追加）/ 细档 t078 / src+tests+README（/optimize 批 1-9，未提交） | 拉取 4d36426（T-079 + v0.6.0）并与本地 /optimize 改动合并：代码零重叠；handover.md 与 ledger-arch.md 以远端为基底重做归档压实（T-074 进度块 / T-078 条目 / P-062~P-071 / 头部栈 / ≤11-19 台账行原文剪切，ledger-arch 取并集）；快照按 v0.6.0 与 T-078 后现状刷新 | /optimize 批 1-9 代码改动仍未提交（src/tests/README 等 41 文件）；合并后重建 0 错误 0 编译警告，ctest 79 槽全绿 |
| 2026-11-29 20:42 | Agent_20261129201800 | 头部 / 历史任务(T-080 相关坑) / 踩坑记录 / 台账 / 头部栈压实归档 | 「桌面闪退」取证：explorer 20:28:51 c0000409（强杀宿主后孤儿钩子 DLL 触发）；关联同日 19:23:10 dll_unloaded c0000005；P-080 入账，根修列 T-081 候修 | 当前 explorer(20160)+PopTools(25620) 新构建双稳定，新 DLL 已注入 |
| 2026-11-29 20:35 | Agent_20261129201800 | 头部 / 快照 / 历史任务 / 踩坑记录 / 台账 / packaging(iss) / requirements / temp_scripts(release 脚本) | T-080：v0.6.0 发版（推送 T-079+bump+iss 摘 dsh 死链下载+Excludes 收口）；Release 462333183+资产 55.3MB；P-078/P-079 入账 | 构建 ctest 绿；releases/latest 验证 0.6.0；本机 PopTools 已重启 |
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
