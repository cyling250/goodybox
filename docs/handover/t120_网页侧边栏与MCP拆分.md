# T-120 细档：GAH 网页侧边栏改版 + 内置 MCP 九模块拆分 + 弹性侧划线

> 需求单：[requirements/20261204-gah-web-sidebar-mcp-servers.md](../requirements/20261204-gah-web-sidebar-mcp-servers.md)
> 本细档是接手开工依据：架构、协议、迁移规则、坑与验证全在此，无需回看对话。

## 0. 用户四项裁决（AskUserQuestion 定档）

1. **内置 MCP 组织深度 = 真拆多个 server**（否决展示层分组/工具名分域两案）——9 个独立 exe。
2. **「其余设置参考 ZCode 构建」= 网页侧智能体全家桶**：网页新增「智能体设置」（模型API/思考强度/上下文/提示词合并）；桌面类设置留原生对话框。
3. **打开文件夹 = 内置去掉按钮**（内置 MCP 无自有文件夹是 bug 根因）；用户自定义 MCP 保留并打开其命令所在目录。
4. **侧边栏 = 分区导航**：工作区（对话/收件箱/自动化任务/上下文管理）/ 扩展（技能/MCP）/ 设置（智能体设置）；原「个性化提示词」并入智能体设置。

用户追加需求：**GAH 网页导航与原生软件设置导航都加「弹性侧划线」**（elastic-tab-indicator v2 竖直改造，参考 https://donglang.linter.top/effects/elastic-tab-indicator.md ——前沿 300/20、后沿 90/17、mass=1、子步 1/240、SETTLE 850ms、WAAPI 采样+rAF 联动、减少动态直落位、脚本失败内容仍可见）。

## 1. C++ MCP 拆分（src/mcpserver/）

- **模块目录** `McpModules.h/.cpp`：9 模块（calendar日历5/todo代办5/activity活动监控3/box收纳盒3/translate翻译1/system系统设置3/capture截图识别4/search全局搜索1/digest摘要6，合计 31）。`runMcpServerModule(const char* moduleId, argc, argv)` 为公共 stdio 泵（原 main.cpp 参数化；**模块 id 由 module_main.cpp 运行时传入**——宏只注入 exe 目标的薄入口编译单元，静态库实现拿不到，见坑 §5.1）。
- **旧 exe 退役**：`goodybox_mcp_server.exe` 目标删除（main.cpp 已 rm）；新目标 `goodybox_mcp_<模块>` ×9（CMake foreach，`GOODYBOX_MCP_MODULE=<id>` 裸 token）。
- **归属派生**：`DomainToolEntry.module` 由注册表构建末尾按**名前缀整表派生**（moduleOf lambda，与 gah/test 的 moduleOf、C++ coreToolModule 三处同规则）；新增工具按既有前缀命名即自动归对。
- **改名 5 件**（旧名经 `mcpNormalizeToolName` 别名兼容，CRON 提示词/agents-seed 已同步换新名）：
  - goodybox_write_daily_digest → goodybox_digest_write_daily
  - goodybox_read_daily_digest → goodybox_digest_read_daily
  - goodybox_write_monthly_digest → goodybox_digest_write_monthly
  - goodybox_read_monthly_digest → goodybox_digest_read_monthly
  - goodybox_ocr_image → goodybox_capture_ocr_image
- **过滤口径**：`mcpToolDescriptors(moduleId)` / `domainToolDescriptors(moduleId)`（id 空=全量，单测沿用）；每 exe 的 tools/list 只含本模块工具；tools/call 分发仍查全表（未暴露的他模块工具可受理=与合并版行为一致，不做二次隔离）；serverInfo.name = `goodybox-<模块>`（mcpHandleFrame 加 serverName 参数）。
- **OCR 引擎只随 capture 模块装配**（RapidOcrService 冷启动成本，其余 8 模块不付）；全模块统一 QGuiApplication。
- **心跳不变**：tools/call 每次 `touchMcpHeartbeat`（runtime visibility 链路不受拆分影响）。

## 2. gah 侧车（gah/src/）

- **config.json schema v2**（config.ts）：`mcp: { dir?, builtin?: Record<id,{enabled}>, servers?: Record<name,{command,args?,env?,enabled?}> }`；旧单 server `{command,args}` 加载时读侧迁移为 `servers.custom`（只读不写回）。`ProviderConfig` 增 `apiKey?`（本机单用户档，env 缺失兜底）。
- **McpHub**（mcp/client.ts，替代 McpManager）：多 server 对账式管理——`reconcile(specs)` 差分拉起/停收（形态变=重启、failed 每次重试、永不抛）；`allTools()`（只含 connected）/`snapshot()`（connected/failed/disabled 三态+错误摘要）；用户 server 自定义 env 时显式并上 `process.env`（SDK 会整体替换默认继承环境）。
- **模块目录镜像** `mcp/modules.ts`：MCP_MODULES（id/title/description/exe，与 C++ McpModules.cpp 两处同步改）+ normalizeToolName。
- **loop**：`AgentLoop::setTools()`（MCP 增删启停热重建工具面，下一轮生效，免侧车重启）。
- **provider 热更新**：`OpenAiCompatProvider::updateConfig/getConfig`（baseURL/apiKey/model/presetId 进程内重建）；`Compactor::setContextTokens`；`providerGet/providerSet/providerTest` 三端点（网关 `GET/POST /provider`、`POST /provider/test`——测试=临时 provider 发真实最小请求 20s 上限）。`POST /model-config`（thinking 快捷口）保留，落 persistConfig 统一写盘（tmp+rename 原子替换）。
- **MCP 端点**：`POST /mcp/module {id,enabled}`（builtin 启停热生效+持久化，enable=true 删键保持配置面最小）；`POST /mcp/servers {name,command,args,env,enabled}`（upsert）；`POST /mcp/servers/delete {name}`；`POST /open-dir {kind:"mcp-user", name}`（命令带路径分隔符→其所在目录，裸命令名→GAH 家目录）。
- **MCP 目录解析**：`config.mcp.dir` → env `GAH_MCP_DIR`（GoodyBox 注入 exe 同目录）→ 旧 `GAH_MCP_SERVER` 的目录 → 空（仅内置工具）。
- **web-state 迁移**：`disabledTools` 读时经 normalizeToolName 旧→新（文件不重写，写回自然落新名）。
- **serverInfo 名**：initialize 应答 `goodybox-<模块>`。

## 3. 网页（gah/web/index.html 单文件重构）

- **侧边栏布局**：`body{display:flex}` + `aside#side`（186px，三分区 nav）+ `#content`（滚动区，内层 860px 居中）。`role="tablist"` 垂直 + 分组标题 div；`?view=<栏目>` query 直达（脚本末尾执行，避 `promptDirty` 等 let 的 TDZ）。
- **弹性侧划线 ETI**（竖直改造，参数与参考版一致）：上下两沿各跑一条 mass=1 阻尼弹簧（下移时前沿=下沿硬 300/20、后沿=上沿软 90/17，上移互换）；连点经 `readLiveEdgeState()` 继承实时位置与速度；WAAPI 102 帧采样轨迹驱动 `.eti-bar`（translate/height），rAF 按条中心 `interpolateIndex` 联动标签色值（--dim→--fg）/scale 1.08/过半 600 字重；内容页过冲平移淡入淡出=新页跟随**前沿弹簧归一化进度**（过冲免费来自物理），旧页 120ms 淡出。减少动态→直接终态；`data-eti-ready` 未挂时 CSS 退化静态高亮条（`.nav-item.active .nav-label::before`）；ETI.init 全程 try/catch，失败=仅无动画。
- **智能体设置页 `#view-agent`**：模型 API（预设下拉 deepseek/glm/openai/custom 自动带 URL/模型、BaseURL、Key 密码框+显隐、模型名、测试连接、保存）/生成参数（thinking 下拉即时热切换走 /model-config + 上下文上限）/人格层只读 details + AGENTS.md 编辑（原提示词页整体迁入）。
- **MCP 页 `#view-mcp`**：内置区 9 模块卡片（标题/状态点 connected-fail-off/整组开关/`<details>` 工具清单逐工具开关）；用户自定义区（列表行+启停+编辑/删除/打开文件夹 + 单例添加表单：name/command/args 空格分隔/env 每行 KEY=VALUE/enabled）。内置无「打开文件夹」按钮（用户裁定）。

## 4. C++ 应用侧

- **GahModule**：退役 T-119 的 `syncProviderConfig`/`hotRestartSidecar`/settingsChanged 联动（网页成唯一编辑口）；新增 `migrateProviderFromIni()`（首启一次性：config provider.apiKey 空且 INI translate/apiKey 有值 → 迁入 key/baseURL/model+id 映射+apiKeyEnv/contextTokens 兜底，QSaveFile）；env 注入 `GAH_MCP_SERVER` → `GAH_MCP_DIR`（存在 goodybox_mcp_calendar.exe 才注入）；新增 `gahOpenView(view)` + `AppServices::gahOpenView` 槽（网关 URL 追加 `&view=`，URL 未就绪经 m_pendingView 捕获后补开）。
- **Settings**（core）：`apiBaseUrl()/apiKey()/apiModel()` 改 **config.json provider 节优先**（`gahProviderField` 现读不缓存），空则回落 INI 旧键（只读遗档）；新增 `apiXxxRaw()`（INI 直读，迁移用）。`apiFormat()` 原样保留（无 UI 再写，默认 openai）。Translator/划词等消费方零改动即跟随新真源。
- **SettingsDialog**：API 组（接口格式/BaseURL/Key/模型/测试连接）整组移除 → 「智能体设置（网页）」跳转卡（按钮 → `gahOpenView("agent")`）；GAH 管家组保留（常驻/状态/入口/待办自动管理）；commitSettings 删 4 个 API setter；头文件删对应 8 个成员 + ApiTester 前置声明。
- **ElasticNavIndicator**（新组件 `src/ui/settings/`）：Qt 版竖直弹性侧划线——QListWidget 视口覆盖层（WA_TransparentForMouseEvents+NoSystemBackground，paintEvent 取 `fluentTheme(systemSchemeDark()).accent` 随主题）；同参数双弹簧（300/20、90/17），QTimer 16ms 帧 ×1/240s 子步半隐式欧拉，收敛（<0.5px 且 <4px/s）停表；首定位/减少动态直落位（减少动态=Win32 `SPI_GETCLIENTAREAANIMATION`——Qt 6.8 的 QStyleHints 无 isReducedMotion）；行几何 `visualItemRect` 上下收 7px。

## 5. 本任务坑（已收录主档 P-111）

- **§5.1 → P-111**：编译期宏只注入 exe 的 module_main.cpp，静态库内实现字符串化得到的是标识符本身（`unknown module 'GOODYBOX_MCP_MODULE'`）——模块 id 改运行时传参。
- MSVC `/D X="v"` 引号被吃 → 裸 token + 两级宏字符串化（GOODYBOX_MCP_STR）。
- Qt 6.8 无 `QStyleHints::isReducedMotion` → SPI_GETCLIENTAREAANIMATION。
- `settings_injected_roundtrip` 被新读序遮蔽（本机真实 config.json 的 GLM baseURL 盖过测试注入 INI）→ 测试改 `apiBaseUrlRaw()` 断言 INI 往返语义。
- 网页 `?view=` 直达若在脚本前部执行，refreshAgent 会写后置 `let promptDirty`（TDZ）→ 直达挪脚本末尾。

## 6. 验证记录（2026-12-04）

- gah：`tsc --noEmit` 干净；vitest 106 绿 2 skip（含新 McpHub reconcile 三态/对账停启用用例、真 digest exe 集成用例 6 件契约全等；skip 项在 exe 构建后于 C++ 侧验证）。
- C++：build-check **0 代码警告**（windeployqt "Translations" 提示为固有输出非代码警告）；ctest 115 全绿（新增 `mcp_module_split_catalog`：9 模块目录/31 件全集=九模块不重复并集/改名别名/抽查 capture=4、calendar=5）。
- 真机协议冒烟：`goodybox_mcp_digest.exe` initialize（serverInfo=goodybox-digest）+ tools/list 只含摘要域。
- 独立侧车浏览器 E2E（临时 GAH_HOME + GAH_MCP_DIR=build-check/Release，端口 18923）：侧边栏三分区结构 ✓；MCP 页 9 模块全部「已连接」工具数 5/5/3/3/1/3/4/1/6 ✓；智能体设置页三段齐全 ✓；弹性侧划线几何实证（etiReady=true、bar x=10 w=3 y=391 h=22 恰嵌活动项内、labelScale=1.08、fontWeight=600）✓；端到端热操作（provider 保存 ctx 131072→65536 读回一致；translate 模块关→disabled 且工具面 31→30、开→connected）✓。
- 生产：`build/` 重链 0 警，旧 `goodybox_mcp_server.exe` 已删，9 模块 exe 就位；ctest 生产目录绿；GoodyBox.exe 已重启恢复常驻。

## 8. 批二（用户验收反馈三连，2026-12-04 晚，已落地）

1. **原生设置双高亮根修**：QSS `::item:selected` 自带 `accentSoft` 行底 + `border-left-color: accent` 静态左条（Win11 NavigationView 老语义），与 ElasticNavIndicator 弹性条叠成两根——QSS 选中态改为 `background/border-left-color: transparent`，只留文字加重；**弹性条为选中唯一指示**（hover 行底保留）。
2. **网页「消失再出现」根修**：离散采样取证排除指示条本身（轨迹连续全程可见），真凶=内容页切换旧页瞬隐+新页透明淡入的空窗——改**交叉淡出**：`retireView()` 让旧页 absolute 叠层驻留 160ms 淡出后 hidden（`#contentinner` 加 position:relative），新页弹簧滑入 opacity 曲线 1.6→2.2 提前显形；连点由 switchView 开头清算逻辑强制收残留（retire 回调晚到幂等无害）。实证：过渡 80ms 旧页 opacity 0.28 驻留、新页同屏，结束后旧页干净清样式。
3. **GAH 网页风格对齐软件设置（Fluent 暗色）**：`:root` 变量整组换 FluentTheme.cpp dark token（bg #202020/卡片 #2A2A2A/线 #383838/文字 #FFFFFF·#969696/accent 蓝 #5B93FF）；字体改 Segoe UI Variable 栈；硬编码色全量替换（输入框 #323232+边框 #454545、气泡 accent 18% 透明、代码块 #1C1C1C、开关/标签/状态点换 token）；ETI 联动色 MUTED/ACTIVE 换 (150,150,150)/(255,255,255)。**改色先改 FluentTheme.cpp 再同步 web（注释已标两处同步）**。
4. **复用收口**：ElasticNavIndicator 的减少动态探测退役自家 SPI 副本，改调 `fluent::clientAreaAnimationEnabled()`（FluentTheme 单一出处，P-091 先例同款）；「一套逻辑」口径=平台不同（JS/Qt）无法字面共用实现，参数与行为规范以细档 §弹性侧划线为唯一来源+两侧镜像注释同步，可共用的系统探测已收口。

批二验证：网页浏览器复验（Fluent 配色截图/蓝条唯一高亮放大图/交叉淡出采样）；Qt 侧 build 0 代码警告+ctest 116 绿+生产重链重启（--quit 净退）。

## 9. 批三（用户复验反馈，2026-12-04 晚，已落地——纯网页两处 CSS）

1. **悬停灰底盖住蓝条根修**：`.eti-bar` 在 `#mainNav` DOM 前列，被后绘制的 `.nav-item:hover` 灰底压住（悬停选中项时条"消失"）——`.eti-bar` 加 `z-index:2` 提层，灰底与蓝条共存（截图实证：MCP 项 hover 态蓝条清晰）。
2. **侧栏差异化 margin**：组内条目 `#mainNav gap 2px→1px` 紧凑；组间 `.nav-group` 上边距 `10px→16px` 拉开——同类紧凑、异类分组（扩展组内技能↔MCP 紧邻，工作区/扩展/设置三组视觉分明）。
3. 取证插曲：验证截图底部曾出现重复「自动化任务」文字——DOM 探查证实为 IAB 截图管线合成残影（nav 顶部内容镜像进 clip 底部），页面本身无此元素，真实浏览器不受影响，**勿据截图误改 DOM**。

批三无需重链（纯 web 改动，侧车现读文件，用户刷新浏览器即生效）。

## 10. 已知边界与后续候选

- tools/call 分发查全表（未暴露工具可被点名调用）——与合并版一致，未做进程内二次隔离（威胁模型不变：本机任意进程可拉起任一 server）。
- 用户自定义 MCP 首期仅 stdio；http/sse 未做（需求单代决③）。
- INI 旧 API 键成只读遗档：Settings 写 setter 仍在（测试/兼容），UI 无入口；一次性迁移后不再回写。
- 原生设置对话框的弹性侧划线（批二已修双高亮）**仍待用户人眼验收**。
- MCP 页当前无「重连」按钮（遗留候选，McpHub.reconcile 已具备能力，加个按钮即可）。
