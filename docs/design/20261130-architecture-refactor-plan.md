# GoodyBox × DSH 架构改造优化计划

> 状态（2026-12-02）：Phase 1/2 已落地（T-084/T-085），Phase 3（dsh bundle 化）未动工；DSH 相关章节已被 [20261202-agent-harness-blueprint.md](20261202-agent-harness-blueprint.md)（GAH 路线）取代，本文仅作历史存档。
>
> 状态：已评审·修订版（2026-11-30）· 依据：当日架构讨论（功能全景归纳 + 用户三决策）＋三路代码取证评审，七条意见已并入（见 §3 决策记录第 5 条）
> 状态注记（2026-12-08）：本文定调的官方 dsh 桌面端路线已于 2026-12-02 随 T-104 退役（桌面端退役 + 会话清隐，现行网页版 DSH 亦非此路线）；本文 Phase 3 bundle 化架构改造计划仍在挂账待动工（动工条件见 handover.md 当前任务块），正文保留作历史存档。
> 状态注记（2026-12-14）：本文提及的 DshDesktopSetupService（含 Paths::dshSetupDir）已随死代码退役删除（服务类全库零调用），正文提及保留作历史存档。
> 执行智能体：Agent_20261128115200
> 一句话定调：**GoodyBox = Windows 桌面能力层（C++，只长"能力"）；DSH = 对话与 agent 编排层（原生，只长"智能"）；MCP exe + 文件约定协议 = 两层之间唯一的桥。**
> 加功能判据：需要钩子/注入/屏幕像素/低延迟 → C++ 层；否则 → DSH 层（schedule、AGENTS.md、prompt、bundle 组合）。

## 0. 背景

- T-078 拍板"官方桌面端做主界面、GoodyBox 退后台服务"；T-083（2026-11-30）落地：安装向导、默认工作区预置、人格基线写入、cron 日报任务、日历摘要实时刷新——验证了"幂等预置 + 文件约定 + MCP 工具"的对接姿势。
- 用户重申方向：能搬进 DSH 的搬进去（自研/照抄 Harness 都不如原生）；同时要求功能**模块化、高内聚低耦合**。

## 1. 模块化现状评估（回应"当前功能是否模块化设计"）

### 1.1 已经做对的（保持不动）

| 机制 | 位置 | 效果 |
|---|---|---|
| 功能模块注册表 | `app/IFeatureModule` + `FeatureRegistry` + `AppServices` | 拔插功能 = 组合根删一处 `add()` + CMake 删一个目标；模块间零 include |
| 能力槽窄接口 | `AppServices` 槽位（captureActive/ocr/notify/desktopSurface…） | 跨模块交互唯一合法通道，耦合点显式可数 |
| UI 按功能分库 | `ui/` 每功能一库，聚合 INTERFACE | 界面与域逻辑分层 |
| MCP 独立目标 | `mcpserver/` 纯函数库 + exe | 工具逻辑可单测（domain_tests 已覆盖入参校验） |
| 域逻辑下沉 core | annotation/calendar/box/monitor/translation… | UI 无业务 |

结论：**骨架已是模块化**，无需推倒。债务在"模块内部的职责聚合"与"跨进程约定的口径统一"，见下。

### 1.2 四笔耦合债（本计划的 Phase 1 逐条收口）

| # | 债 | 现象 | 危害 | 收口动作 |
|---|---|---|---|---|
| D1 | 数据路径四套口径 | dataRoot 双层 `GoodyBox\GoodyBox\`（P-067）、calendar 单层 `GoodyBox\calendar\`、box 单层 `GoodyBox\box\`（BoxCatalog.cpp:57，原计划漏列）、dsh 家 `~/.dsh\`，各模块自拼字符串（实证：dataRoot 9 处独立物化跨两进程、captures 3 模块各拼、digest 4 处） | 路径写错=静默写错家（P-073 实锤过）；bundle 化后 TS 侧还要再拼一遍 | 新建 `core/paths/Paths.h` 单一出口：dataRoot() / calendarDir() / dshHome() / monitorDir() / capturesDir() / digestDir() / setupDir()；**收口不改值**——calendar/box 维持单层 env 口径原值，只统一出口，值迁移留 Phase 4；带 setDataDirOverride 对等测试注入口（domain_tests 七处用例依赖现有 override，无钩子 ctest 红）；全工程替换；单测钉住 |
| D2 | DshModule 职责超载 | 唤起+悬浮球+心跳+四类预置（patch/人格/工作区/调度）全在一个类 | 智能层对接逻辑与桌面服务混在一起，越长越难测 | 拆 `app/modules/dsh/DshProvision.{h,cpp}`：只做幂等预置（纯函数化 JSON 构造），DshModule 只留唤起/球/心跳/摘要监听 |
| D3 | 预置逻辑无单测 | workspace/schedule 的 JSON 是手搓的，格式对不对只靠真机 | 官方 schema 一升级就是静默坏档（schedule 文档明说坏档拒载） | 预置 JSON 构造抽纯函数（输入环境路径 → 输出 QJsonObject），domain_tests 对照官方样例断言 |
| D4 | 提示词/模板漂移 | AGENTS.md 模板、schedule prompt、iss 注释分散各处，升级靠人肉同步 | agent 行为与工具能力脱节 | 模板全部收进 `DshProvision` 常量区 + 托管标记刷新机制（AGENTS.md 已做，schedule 任务沿用同一套） |

### 1.3 MCP 工具面盘点（bundle 化的边界事实，25 件）

> 本节为 2026-11-30 时点盘点；现工具面数量以 src/mcpserver 现状为准（2026-12-02 实数 31 件：基础 7 件 + McpToolsDomain 域工具 24 件，含 T-088 增代办域 5 件与 T-093 增 goodybox_search_files）。

| 类别 | 工具 | 依赖 | bundle 可搬性 |
|---|---|---|---|
| 纯文件读 | activity_daily、digest_list/search、read_daily/monthly、capture_history_list/search、box_catalog_get、calendar_tasks_get、calendar_settings_get | monitor/、dsh/、captures/、box/、calendar/ 目录文件 | ✅ TS 直读（需重写解析+打码逻辑，见风险） |
| 纯文件写（已有跨进程文件协议） | write_daily/monthly、box_add/remove、calendar_task_add/delete、calendar_settings_set | box/calendar/settings 走写文件 + touch dirty（ExternalSyncWatcher 监听）；write_daily/monthly 直接落盘、由 DshModule 摘要监听触发刷新（不走 dirty）——两条链都是谁写都触发 | ✅ 可搬（写协议天然支持第三方写入方） |
| 边界 | activity_settings_get/set、system_settings_get/set、system_info | GoodyBox.ini（QSettings 私有格式）+ 广播 | ⚠️ ini 读写保真有坑（转义/类型），建议留 exe 或设计导出只读快照 |
| 必须活进程 | capture_screenshot（QScreen 虚拟桌面截屏）、ocr_image（RapidOCR 子进程 ~775MB）、translate_text（网络+密钥+协议兜底） | 常驻进程能力 | ❌ 留 exe（screenshot 或可由 dsh 内置 computer-use 替代，PoC 验证后再砍） |

## 2. 分阶段计划

### Phase 1 —— C++ 解耦收口（高内聚低耦合，本计划核心）·体量 2×M（两段）

> 执行顺序（评审后定）：**T-083 真机验收＋提交 → P1-1 → P1-2+P1-3 → P1-4**。P1-1 波及约 20 文件/30+ 拼点、跨主程序与 mcpserver 两进程，单独一段；P1-2/P1-3 与 T-083 未提交改动同文件叠加，必须在其提交后合并一段做。

| 项 | 内容 | 验收 |
|---|---|---|
| P1-1 | `core/paths/Paths.h` 路径单一出口，全工程替换。点名清单（评审补全）：CalendarSettings、BoxCatalog/BoxModule、DshModule、DshDesktopSetupService(setupDir)、McpToolsDomain、McpTools、mcpserver/main、CaptureHistoryJob、PinWindow、ActivityStore、MainThreadProbe、MainWindow/ExternalSyncWatcher、SettingsDialog(UI 文案)；不在范围：%TEMP%、exe 旁（ini/tempGoodyBox/DLL/crash）、PicturesLocation | 构建 0 警告；ctest 全绿；`paths` 用例断言各目录拼接；**行为不变**（各出口返回值与现口径逐一相等） |
| P1-2 | DshModule → DshModule（唤起/球/心跳/摘要监听）+ DshProvision（patch/人格/工作区/调度四预置）。**前置：T-083 真机验收＋提交后开工**（预置代码与 T-083 未提交改动同文件同区域，先动则两批 diff 无法区分） | 两文件职责注释清晰；模块对外接口（dshOpenChat 等）不变 |
| P1-3 | 预置 JSON 构造纯函数化 + domain_tests 用例（workspace 域、schedule 域各一组，对照官方文档样例） | 用例覆盖：空表注入/已有不覆盖/坏档不碰/标记只种一次 |
| P1-4 | README 架构段与 handover 快照同步本次分层定调 | 文档与代码一致 |

### Phase 2 —— 月报滚动更新（用户已拍板：滚动更新）·体量 S（半天内）

| 项 | 内容 | 验收 |
|---|---|---|
| P2-1 | 日报 cron 任务 prompt 模板 v2：追加"写完日报后，若今日为月末窗口（≥28 日）或当月月报落后于日报超 7 天，调 goodybox_read_monthly_digest + goodybox_write_monthly_digest 滚动更新当月月报（同样单文件增量）" | 模板进 DshProvision 常量区 |
| P2-2 | 托管任务升级机制：schedule.json 里已种任务 prompt **与已知旧版模板逐字相等** → 判定托管、原位升级到最新模板（status/历史不动）；与任何已知模板都不等 → 视为用户改造、不动。不以文本内「GoodyBox 预置」标记为可覆盖依据（用户可保留标记句改写其余内容，按标记升级会静默覆盖用户改造） | 用例：升级路径 + 用户改造跳过路径 |
| P2-3 | AGENTS.md 基线同步月报滚动规则（托管刷新已支持） | 真机：一次触发后 daily 与 monthly 都更新 |

### Phase 3 —— dsh bundle 化（用户拍板：先写好计划，动工另批）·立项准备

- **P3-1 PoC 选型（先做，1 个工具）**：新目录 `dsh-bundle/`（或独立仓库）放 npm 包：`package.json`（`dsh.bundle.patch` 字段）+ `cordis.patch.yml` + Host 侧 TS 服务，先搬 `goodybox_activity_daily`（只读、逻辑闭环：JSONL 解析+打码+汇总）。选它的额外依据：C++ 侧已有 `mcp_activity_daily_streams_and_whitelist` 用例，可作 bundle 与 exe 输出一致性的对照基准；`dsh.bundle.patch` 字段格式仓内核实不了，动工时以官方文档为准。验收：dsh 会话内直调 bundle 工具取数成功，与 exe 版输出一致。
- **P3-2 安装编排**：GoodyBox 预置侧新增 bundle 安装链（npm install 到 `~/.dsh/profiles/desktop/node_modules/` + patch 追加条目），幂等 + 版本比对；exe 保留 screenshot/ocr/translate + ini 边界四件（activity_settings_get/set、system_settings_get/set）共七件；system_info 不读 ini（纯上下文拼装，McpToolsDomain.cpp:439），归入可搬集。
- **P3-3 发布策略**：bundle 独立版本号（与 GoodyBox 解耦）；开源发布（GPL-3.0 兼容性核对——dsh 是 MIT，无冲突）。
- **风险与回退**：①官方 cordis patch/bundle 格式演进 → bundle 兼容矩阵锁定 dsh 版本，坏档只影响 bundle 不影响 GoodyBox 主功能；②解析逻辑双实现漂移（C++ exe 与 TS bundle 并存期）→ 以 bundle 为准、exe 工具保留但文档标注"兼容通道"；③ini 类工具不搬（见 1.3 边界）。
- **动工条件**：Phase 1 落地 + core 功能真机稳定一周 + 用户批准。

### Phase 4 —— 观察项（不排期）

- 悬浮球去留（dsh 成为主界面后价值下降；热键+托盘已够用）——待用户拍板。
- 动态 cordis 插件（沙箱 Host 侧）承载轻逻辑——实验特性，观望。
- capture_screenshot 由 dsh 内置 computer-use 替代的可行性验证。
- 数据路径历史迁移（calendar/box 单层 → 统一层，需带数据搬迁，动用户数据前必须单独确认）；执行时须同步迁 `~/.dsh/storages/workspace.json` 的 path 字段（T-083 已持久化 calendarDir 的 canonical 绝对路径，DshModule.cpp:155,198）与防重种标记口径，否则已种注册表不跟随、也不重种。

## 3. 决策记录（2026-11-30 用户批注）

1. 架构方向：功能模块化、高内聚低耦合；能搬 DSH 的搬 DSH（原生优先，不重写 Harness）。
2. 月报：**滚动更新**（随日报任务顺带，零新任务）。
3. bundle 化：**先出计划，动工另批**（即本文件 Phase 3）。
4. （沿用 T-078）官方桌面端做主界面；毛玻璃/截图/钩子类功能不搬（Electron 进程边界做不到，维持原判）。
5. （2026-11-30 评审·用户采纳）七条意见并入：D1 扩为四套口径＋收口不改值＋override 测试钩子；P1-1 清单补全＋行为不变验收；P1-2 前置 T-083 提交；P2-2 改版本化逐字比对（弃"含标记即覆盖"）；P3-1 补一致性对照基准；P3-2 exe 留七件、system_info 归可搬集；§1.3 dirty 表述修正；Phase 4 补 workspace.json 迁移联动。

## 4. 明确不做（边界）

- 不自研 / 不 C++ 重写 Harness。
- 不把日历/收纳盒/截图/活动监控搬进 dsh（依赖 explorer 注入、全屏画布、LL 钩子——见 1.3）。
- 不在 Phase 1 前动 bundle（先收口路径与预置，TS 侧才有稳定口径可拼）。
