# T-150 细档：定时三件套 LoopError 根修（CLI 域面漏登记 + 数据根漂移）

> 任务：用户报「定时三件套 失败……LoopError: 超过回合上限 32，修一下」（2026-12-16 08:00 run）。
> 执行智能体：Agent_20261216102200。状态：**已完成**，等 12:00 定时任务自愈验证。

## 现象

- GoodyBox 自动化任务面板：内置「记录归纳」每 2 小时一次、月报探查每晚，自 2026-12-12 18:00 起全数失败，`gah/outbox/sent/*.md` 均为 123 字节的 `LoopError: 超过回合上限 32`。
- `dsh/daily/` 日报文件断更于 2026-12-11.md（02:00）——恰是 T-138（v0.7.0，12-11 20:51）上线时刻。
- 08:00 run 的 turn-1 工具结果（UI 面板）：cmd 报 `"F:/GoodyBox/desktop/build/Release/goodybox-cli.exe" 不是内部或外部命令` ×2（activity_daily/digest_read_daily 两并行调用）。

## 根因（三层叠加）

1. **CLI 域面漏登记（主因，P-134）**：T-138「内置接口转 CLI」把 activity_daily + digest_read/write_daily + digest_read/write_monthly 共 5 件的**描述符**留在了 `McpTools.cpp mcpToolDescriptors()`（MCP 协议面，T-138 起无任何进程暴露），但 `McpToolsDomain.cpp domainToolRegistry()`（CLI 唯一分发表）没有注册它们——AI 照 AgentHarness 提示词调 `activity_daily` 必得「未知工具」，反复重试烧满 32 回合。
   - 之所以没人发现：域测 `mcp_module_split_catalog` 断言的是**两表并集=31**（mcp 面 7 + 域面 24 = 31 ✓ 绿），单表缺件不报错。
   - 5 件的 run\* 实现（`runActivityDaily/runWriteDailyDigest/runReadDailyDigest/runWriteMonthlyDigest/runReadMonthlyDigest`）一直在 McpTools.cpp/.h——只缺注册，不缺实现。
2. **CLI 数据根漂移（同源独立 bug）**：cli_main.cpp 不设 applicationName/organizationName，`Paths::dataRoot()`（QStandardPaths::AppLocalDataLocation）漂到 `%LOCALAPPDATA%/goodybox-cli/`——`digest_list` 实测恒返回 count 0（真实日报在 `%LOCALAPPDATA%/GoodyBox/GoodyBox/dsh`），system_info 自曝 `data_dir: .../goodybox-cli`。T-147 只修了 dirty 通道（touchDirty→dirtyRoot），数据根本身未修。
3. **活体 AGENTS.md 旧口径**：GAH 家 `AGENTS.md`（种子「仅缺才建」策略，12-02 版）职责边界写的是 T-120 改名前旧名（`goodybox_read/write_daily_digest`、`goodybox_ocr_image`），且旧名经 CLI 归一（仅前缀增删）**并不**映射到新名；双禁令 #2 还是 T-140 之前的「工作区外零触碰」旧政策。已按现行源码口径（gah/src/prompt/agents-seed.ts）就地同步。

## 修复清单（函数级）

| 文件 | 改动 |
|---|---|
| src/mcpserver/McpToolsDomain.cpp | domainToolRegistry 追加 5 件注册（描述符从 mcp 面原样搬入；handler 走 `Paths::monitorDir()`/`Paths::digestDir()` 单一出口，`Q_UNUSED(dataRoot)` 同 touchDirty 口径）；moduleOf 前缀 `goodybox_activity_settings`→`goodybox_activity_`；reg.reserve 24→29 |
| src/mcpserver/McpTools.cpp | mcpToolDescriptors 撤下同 5 件（核心面只剩截图两件——QCoreApplication 承载不了 QScreen）；coreToolModule 收窄 |
| src/mcpserver/McpTools.h | coreToolModule 注释同步 |
| src/mcpserver/cli_main.cpp | main 里补 `setOrganizationName/setApplicationName("GoodyBox")`（数据根与桌面同源）；`--data-root` 时追加 `Paths::setDataRootOverride()`（否则走 Paths 单一出口的工具不吃该 flag——已实测踩过：隔离写第一次落到真实根） |
| tests/domain_tests.cpp | `mcp_module_split_catalog` 追加「CLI 域面必含 5 件」断言；新增 `mcp_domain_cli_face_dispatch_roundtrip`（runDomainTool 分发：activity since 窗口过滤 + digest 日报/月报写读往返，Paths::setDataRootOverride 隔离） |
| %LOCALAPPDATA%/GoodyBox/gah/AGENTS.md | 职责边界换新名（capture_screenshot/ocr_image 从 CLI 清单撤下——CLI 不可分发）；双禁令 #2 换 T-140 授权范围口径 |

GoodyBox.exe **零改动**（提示词里的 unprefixed 工具名经前缀归一即命中，无需重建、无需重启在跑实例）。

## 验证基线（2026-12-16 10:2x，全部实测）

- `goodybox-cli tools` → 29 件，5 件全在；`system_info` → data_dir=`C:/Users/35160/AppData/Local/GoodyBox/GoodyBox`
- `digest_list` → count 10（真实清单，路径正确）；`digest_read_daily 2026-12-11` → 真实日报全文
- `activity_daily --json {"since":"2026-12-16 06:00"}` → timeline count 19（09:50–09:56 实时活动）
- `--data-root <临时目录> digest_write_daily` → 落盘临时目录 ✓，真实根 daily/ 无新增文件（期间误写的一次已删除）
- ctest domain_tests 全绿；两个新用例单独跑 PASS（QtTest 输出走 `-o file,txt`；直跑 exe 需把 `desktop/tools/qt/6.8.3/msvc2022_64/bin` 加 PATH，ctest 属性已带）

## 未决项 / 下一步

- 08:00 run turn-1 的 cmd「不是内部或外部命令」未复现：Python subprocess 原样复刻（含 libuv 外层引号包裹形态）同命令实测 exe 正常解析（得「未知工具」，非 cmd 找不到）。该报错疑为当刻环境瞬态（FS/AV），不影响本修复；若再现再查。
- 12-12 ~ 12-16 上午的活动增量无日报承载（任务设计为 since 增量，12:00 run 从「上次归纳时刻」续写，历史缺口不回补——月报探查任务只汇总已有日报，天然容错）。
- desktop 仓 5 个文件改动未提交（McpToolsDomain/McpTools/McpTools.h/cli_main/domain_tests），待用户令提交。
- 构建注意：`temp_scripts/build_t150_cli.cmd`（vcvars64 + cmake --build goodybox_cli）；批处理文件必须纯 ASCII（UTF-8 中文注释被 cmd 按 GBK 解析会把 rem 行炸成命令）。
