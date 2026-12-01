# /optimize 优化台账

> 由 /optimize 流水线维护。批次结果、覆盖率进度、续接入口都在本文件。

## 运行记录

### 运行 #1（2026-11-28）

- **运行参数**：空（全域默认优先级：测试保护网 → 代码 → 功能 → UI → 文档）
- **基线 commit**：`02f115f739192191639b0a06dd80d5683cc1135f`（master，工作区干净）
- **项目栈**：C++17 + Qt 6.8.3，CMake + MSVC（VS 2026 生成器）；QtTest 单测 99 用例（tests/domain_tests.cpp）；有 UI（Qt Widgets + QSS，FluentTokens 体系）→ UI 域适用
- **阶段 0 结论**：git 护栏通过；台账新建；无未完成待办续接
- **阶段 1**：✅ 完成。探查 A（功能+代码域，精读 41 文件 ~13900 行）+ 探查 B（测试+文档+UI 域，ctest 实跑 1/1 绿、实际 54 用例非交接文档所记 99）
- **阶段 2 主审**：✅ 完成。组 9 个修改批 + 1 个主档亲自批（见下表）

### 运行后记：拉取 v0.6.0 合并（2026-11-30）

- **起因**：用户指令「拉取最新」。fetch 发现远端 8 个新提交（11-29，`02f115f..4d36426`，tag v0.6.0：T-079 换屏日历消失根修、版本 bump 0.6.0、iss Excludes 收口、T-080 发版入账），与本地未提交的 /optimize 改动共存
- **处理**：`git stash -u` → `merge --ff-only`（本地无领先提交，纯快进）→ `stash pop`。代码/测试/README 零重叠，41 文件干净还原；仅 `docs/handover.md` 与 `docs/handover/archive/ledger-arch.md` 冲突——两个会话各自独立做过一次归档压实
- **易踩的坑**：`stash pop` 带冲突时，git 会把无冲突的 41 个文件直接置为**已暂存**（状态列 `M `），只有冲突文件是未合并态——此时直接 `git commit` 会漏掉冲突文件与全部未跟踪文件。已 `git restore --staged .` 复原为与拉取前一致的「全部未暂存」（43 ` M` + 6 `??`）。同类操作后先看 `git status --porcelain` 的状态列再提交
- **冲突解决**：以远端已提交版本为基底重做批 10。ledger-arch 取并集（远端 29 行 + 本地独有 18 行，`script_20261130_134356_merge_ledger_arch.py`）；handover 由 `temp_scripts/script_20261130_135500_rebuild_handover.py` 从远端版重新生成（489→282 行，各板块回到预算内：快照 60 / 历史 34 / 当前 51 / 坑 102 / 台账 30），全文守恒校验通过（搬移 212 行逐行落归档，来源行去向只有 主档 / 归档 / 改写 三种）
- **归档分册变化**：新建 `header-updates-002.md`、`tasks-078.md`、`pits-062-071.md`；远端已建 `pits-054-061.md`，与本地 11-28 的 `pits-054-065.md` 重复 → 删除本地那份（P-063~P-065 已并入 pits-062-071）
- **验证**：合并后重建 0 错误 0 编译警告；ctest 79 槽全绿（跑前修饰键自检通过）
- **回滚点**：`stash@{0}`（拉取前本地完整状态）+ `temp_scripts/pre_pull_backup_20261130/`（冲突文档两侧原文）——确认无误后可 `git stash drop`
- **随 v0.6.0 更新的认知**：关于框与更新检查改走 `GOODYBOX_VERSION` 宏，版本号只需 CMake + iss 两处同步；v0.6.0 安装包不在本机（本机 dist/ 仍是 0.5.1）；P-080 新坑——强杀 GoodyBox 会使钩子 DLL 成孤儿、数分钟后可致 explorer 闪退，构建前须走托盘优雅退出而非 `taskkill /F`

## 批次计划与结果

| 批 | 内容 | 文件组 | 结果 |
|---|---|---|---|
| 1 | 测试保护网：MCP 入参校验用例 + Translator 清洗抽纯函数 + UpdateChecker 纯函数 + CaptureHistoryJob 日期判定纯函数（各补用例） | tests/ + 4 源文件 | ✅ 通过（+17 用例 54→71，验收 0 缺陷；探查两处描述与代码不符已如实纠偏：UpdateChecker 无校验和逻辑、pruneExpired 实为 mtime 谓词） |
| 2 | MCP 正确性修复×3（满 50 空载荷/OCR 超时伪装成功/pin_vk 错标）+ 17 工具 if-else 链注册表化 | src/mcpserver/ | ✅ 通过（实为 18 工具全注册表化，双基线对照仅 3 处差异=恰两处修复；验收零漂移） |
| 3 | 存储写侧收口：CalendarTaskStore QSaveFile+.bad、BoxCatalog save 失败告警 | core/calendar+box | ✅ 通过（截断写窗口消除、损坏档留证+自愈用例锁定；+1 用例共 74 槽） |
| 4 | CaptureHistoryJob 线程化（prune/解码挪线程池、OCR 等待非阻塞） | src/app/ | ✅ 通过（返工 1 轮修旗标早消费+注释失真；状态机+QPointer+pending 归属防护同先例口径；+3 用例共 77 槽） |
| 5 | OutputController 保存截图 PNG 编码出主线程 | ui/capture/ | ✅ 通过（微返工补真跨年进位断言；save 无格式参数推断行为保持、会话指纹三场景守卫、78 槽全绿） |
| 6 | 死代码清理（assistant setter×9、kLabelPerTick、FeatureRegistry::module、双互斥体、注释残片）+ MainThreadProbe 门控 + busy 静默提示×2 | 零散 9 文件 | ✅ 通过（门控落 instance() 创建处·AI 代决已裁决；mark 7 处判空无解引用风险；YAML 独立验证一致；78 槽全绿） |
| 7 | UI 等待反馈：TranslateCard/OcrPanel 盲等待占位+淡入、SettingsDialog 路径文案/空格/测试连接状态 | ui/translate+capture+settings | ✅ 通过（返工 1 轮补 ✕ 撤占位；editSheet 逐字符等价零漂移、动效路线按顶层/子控件正确选型、78 槽全绿） |
| 8 | UI 动效纪律：悬浮球 reduced-motion（SPI_GETCLIENTAREAANIMATION）+空闲降帧、FluentTheme.h 悬空豁免清理、Box 家族/DshBallFx 豁免声明 | ui/dsh+theming+box | ✅ 通过（返工 1 轮补 leaveEvent 重绘；静态分支视觉同源、波纹短路限 reduceMotion、18 处豁免声明零色值漂移；+1 用例 79 槽全绿） |
| 9 | README 失真修正（Goody→dsh 形态、代理端口 17890、VS 18 生成器、rapidocr、目录树、设置页、功能表、架构段）+ 3 份 design/验收文档状态行 | README+docs | ✅ 通过（追加架构段对齐 1 轮 + zxing 体积数字返工 1 轮；逐条事实独立核对、三份历史文档正文零改动） |
| 10 | handover.md 归档压实（主档亲自做：快照刷新、T-078 条目砍 3 行+细档、三板块超预算归档、头部堆叠收敛） | docs/handover.md | ✅ 完成（492→264 行全部预算达标；四路原文剪切归档：T-074 进度块/pits-054-065/台账旧行/头部堆叠） |

**全部 9 个修改批 ✅ 验收通过（3 批经 1 轮返工闭环），0 批回滚。已提交 `f5c47de`（2026-11-30 14:06，用户确认后提交 master；交接文档记为 T-082）。**

## 主审过滤记录（登记不做/待用户决策）

- [需人工确认] API key DPAPI 加密迁移、UpdateDownloader 哈希校验、box_add 目录边界、monitorOcrSnapshot 默认值、日程 load→save 竞态合并协议、贴图销毁是否豁免历史层、导入日程预览交互、dshSummariesChanged 死信号（是否本就只求翻月刷新）、BoxCatalog 路径归一兼容迁移、ensureMeta 死标记删除、SmartRectDetector 抽测
- [主动降级] F1 主截图链切换 captureVirtualDesktop（CAPTUREBLT 与 grabWindow 分层窗口语义等价性未确认，主功能风险）、waitForSignal 三处抽取（异步链重构风险）、CaptureWindow/CalendarPanel/SettingsDialog 拆分（防过度设计）、domain_tests.cpp 拆分（纯组织重构后置）、浅色 textTertiary 对比度（Fluent 官方档位）、ToolBar 切换过渡（QSS 平台限制）、ClipboardListener/hook 协议/UI 抽测（后置批）
- [工具缺失] OpenCppCoverage 未安装（AGENTS.md 禁止 Agent 下载工具软件）→ 覆盖率基线无法量化，需用户授权安装后下次 `/optimize 测试` 补做

## 覆盖率进度

- 基线：不可量化（工具缺失）。结构化覆盖：54 用例覆盖 annotation/settings/monitor/calendar/box/translation 局部；零测试模块：capture 核心、hotkey、update 全链、mcpserver 16 域工具、app 基础设施、ui 全部、hook DLL（批 1 补 MCP/Translator/Update/CaptureHistoryJob 局部）

## 剩余待办 / 下次续接入口

- **已提交**：`f5c47de`（2026-11-30，49 个文件 +2322/-1140；基线 `02f115f`）。界面改动与两条异步路径（保存截图、截图历史 OCR）仍待用户真机验证
- **待用户决策项**：见「主审过滤记录」[需人工确认] 清单（API key 加密迁移、更新哈希校验、box_add 边界、监控 OCR 快照默认值、日程竞态合并协议、贴图销毁豁免、导入日程预览、dshSummariesChanged 死信号、BoxCatalog 路径归一、ensureMeta 删除）
- **批间遗留（验收发现，非阻塞）**：qr_scan_fixture 相对路径依赖 ctest 工作目录（直跑测试 exe 假报，建议 add_test 补 WORKING_DIRECTORY）；SettingsDialog.cpp:552 hint"托盘菜单可一键启停"文案与 T-069b 后现状矛盾；划词卡片动作按钮 translateRequested lambda 无 busy 提示（与批 6 修的两处同性质）；README:3 标语未含新功能（轻度保守非失真）
- **后置批**：domain_tests 拆分、ClipboardListener/hook 协议/UI 纯逻辑抽测、F1 主链线程池化（需先确认 CAPTUREBLT 语义）、README 架构段后续微调
- **覆盖率**：用户授权安装 OpenCppCoverage 后跑基线（`OpenCppCoverage --cover_children --sources F:\goodybox\src -- ctest -C Release --test-dir F:\goodybox\build --output-on-failure`）→ 下次 `/optimize 测试` 续
