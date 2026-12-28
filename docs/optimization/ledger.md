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
- **覆盖率**：用户授权安装 OpenCppCoverage 后跑基线（路径已迁 **E:\goodybox**：`OpenCppCoverage --cover_children --sources E:\goodybox\src -- ctest -C Release --test-dir E:\goodybox\build --output-on-failure`；工具仍未安装——2026-12-02 实测 where 零命中，AGENTS.md 禁代理自装）→ 下次 `/optimize 测试` 续

## 运行 #2（2026-12-01 ~ 12-02）

- **运行参数**：空（全域默认优先级续接）
- **基线 commit**：`6bc1a34`（master，工作区干净；开工时 GoodyBox.exe 正从 build/Release 运行 → 全程验证走旁路 build-check）
- **项目栈**：同运行 #1（C++17 + Qt 6.8.3 + CMake + MSVC VS 18 2026；QtTest 单文件；UI 域适用）。与运行 #1 差异：源码 1.4 万 → 3.65 万行（45 提交：T-083~T-103，新增秒搜/dsh 预置/日历代办/UI 大改），单代理读不完 → 探查分三路（A 功能+代码非 UI / B 测试+文档+基线 / C UI 八项原则+UI 代码），全程 ≤2 并发
- **阶段 0**：✅ git 护栏过；台账续接（运行 #1 九批已提交 f5c47de，无中断批）；P-080 纪律生效（未碰 build/、未强杀进程）
- **阶段 1**：✅ 探查 A 12 条（新增代码逐条 文件:行）＋探查 B（构建 0 错 0 警、基线直跑 93/0/1；测试结构化覆盖图；README 6 处高风险失真、handover 三板块超预算）＋探查 C（组件×八项矩阵 + 17 条）
- **阶段 2 主审**：✅ 做 30 条组 7 修改批 + 1 文档批；降级 16 条（见下）
- **阶段 3+4**：✅ 全部「修改代理施工 → 验收代理独立取证」闭环，8 批全过零回滚（批 2 修改代理协议中断一次——改动已落盘，主审接跑自测后照常走独立验收）

| 批 | 内容 | 结果 |
|---|---|---|
| 1 | 测试保护网：qr 夹具落点+链接改 ui_theming+UsnJournal 四解析函数抽 usn_detail+11 用例（USN 双布局/USA fixup/DataRun/harvest/通配/断链父链/size 边界/五键热键矩阵/托管升级矩阵/调度序稳定/主题 token 全量） | ✅ 104/0/1（+11），函数体逐字比对零改 |
| 2 | 搜索引擎修复：noUsn 卷永不重试且循环 50ms 空转到不了 60s 重扫（活锁根因）→ reconcileVolumes 纯函数+清旗重试；快照整表回写→脏卷落盘+启动零变更不回写+写失败状态行；parseRecord V2 越界读守卫；size 溢出 UB 守卫；`1mb...10mb` 多点静默错位→报错；停旗改 atomic | ✅ 107/0/1（+3），控制流推演+复跑双证 |
| 3 | SmartRectDetector 析构无限等 → QThread 堆化+wait(2000)+超时放弃泄漏（对齐 UiaTextReader 先例）；CalendarSettings 非原子写 → QSaveFile+坏档 .bad 留证；Settings 五组热键 ~150 行同构 → 三 static 助手 16 函数转发（0 缺省豁免告警） | ✅ 108/0/1（+1），五键对照逐值一致 |
| 4 | DshProvision：坏档被 skeleton 覆写 → parseScheduleDoc 纯函数三分支（坏档跳过交官方自愈）；双写点 QSaveFile；种子标记后置于 commit（失败自动重试种子）；四处升级链去重 −18 行 | ✅ 109/0/1（+1），7 分支等价对照 |
| 5 | MCP：截图临时文件无上限 → 保留 10 张纯函数；日历外观两字段进读写面（主题白名单+20–100 钳）；协议帧 handleMessage 抽纯 mcpHandleFrame（main.cpp 薄壳化）+11 分支矩阵用例 | ✅ 112/0/1（+3），9 分支等价对照 |
| 6A | UI 逻辑文案：三处指向已不存在入口的文案（托盘启停提示/空盒提示/关于「全场景截图软件」）；死 API addTrayAction+trayMenu 删除（零残留）；改键失败红字（errText，同测试连接先例）；空标题回车占位红 2s 反馈；索引状态 1s 轮询 | ✅ 112/0/1（无新用例），构建日志与基线逐字节一致 |
| 6B | UI 视觉动效：SPI_GETCLIENTAREAANIMATION 三份同构收编 FluentTheme（单一出处）+ToggleSwitch 补豁免（全应用动效豁免闭环）；提醒弹窗两行折行省略（原单行截断两行容量形同虚设）；空简介占位 darker(220)→(160)（2.9:1→5.1:1 达 AA） | ✅ 112/0/1（无新用例），grep 单一出处取证 |
| 文档 | README 19 处失真（标语/划词热键 Ctrl+T/缺秒搜/毛玻璃残留/31 件工具/目录树/设置页七页/贴图卡名）；handover.md 484→316 行（快照纠错 8 处、T-103 双条合并+T-102/T-100 压条入细档、冷坑 9 条归 pits-072-091、台账剪 32 行、当前任务清理；175 行搬移守恒校验零违例）；design 计划 §1.3 工具数状态注；t093 细档状态行 | ✅ 独立验收（18 段逐字校验） |

**全部 8 批 ✅（3 批经验收一次通过、批 3 两处收尾微调由主审批示后复验），0 批回滚。已提交 `7e6fc52`（2026-12-02，42 文件 +2358/−693，未推送）。**

## 主审过滤记录 #2（登记不做/待用户决策）

- [需人工确认·沿用运行 #1] API key 明文 ini、UpdateDownloader 无哈希校验（现成 verifySha512Base64 可复用）、box_add 目录边界、monitorOcrSnapshot 默认值、日程 load→save 竞态合并协议、BoxCatalog 路径归一、ensureMeta 死标记、SmartRectDetector 抽测——运行 #1 清单 8 项经探查 A 复核**全部仍在**
- [本轮新登记·需人工确认] AppServices 能力槽跨线程口径、SearchEngine 兼容模式快照日抛策略（每重启整卷游走重建）、mcp serverInfo 版本号钉 1.0.0
- [主动降级 #2] TodoPanel Esc 吞键（护住未提交草稿，改否属产品取舍）、CalendarSearchForm 回车提交（QDialog 默认按钮语义存疑，主审未定档）、保存截图「正在保存」提示（原注释权衡过属噪音，产品口径）、QTextEdit 内联样式/日历字体族两组合并、SettingsDialog 热键三链表驱动、CaptureWindow 草稿拖动全屏 update（红线 4 疑似违反但涉核心绘制路径需真机验证）、TodoPanel 动画帧重复排版（收益推测）、玻璃控件圆角 5/6/7px 归档与三迷你窗直角/圆角统一（多处绘制需真机）
- [后置·沿用] domain_tests 拆分（3427 行单文件，边界建议已列：8 文件 92→112 槽）、F1 主链线程池化（需先确认 CAPTUREBLT 语义）、UI 纯逻辑抽测候选 6 处（remindLabel/parseDomainsText/mbString/qtKeyToVk/swipeAlphaOf/itemKey）

## 覆盖率进度 #2

- 结构化：112 用例（基线 93 + 19），新增覆盖 UsnJournal 双布局解析/USA fixup/DataRun/harvest、SearchEngine 盘位对账、SearchQuery 溢出与区间、五键热键矩阵、DshProvision 托管升级矩阵与坏档判定、TodoScheduler 排序、CalendarTheme 全量 token、MCP 协议帧 11 分支、截图清理、日历外观字段。仍零测试：RapidOcrService 子进程协议、ClipboardListener 并发、GlobalHotKey/钩子族、UpdateDownloader 网络层、mcp stdio 线程层
- 工具化：仍不可得（OpenCppCoverage 未装，禁自装）；源码行覆盖无从量化

## 剩余待办 / 下次续接入口（#2 后）

- **已提交**：`7e6fc52`（2026-12-02，运行 #2 单提交；基线 6bc1a34，42 文件 +2358/−693；+19 用例 93→112；handover 484→316；未推送——推送待用户）
- **待用户真机验证**：①改键失败红字/空标题占位反馈/索引状态轮询 ②减少动效豁免（关系统动画后开关/卡片全直达终态）③提醒弹窗两行省略与空简介对比度 ④关于弹窗与三处文案 ⑤秒搜多点区间与超大 size 报错 ⑥脏卷落盘写放大减少 ⑦MCP 日历外观对话控制——清单已入 handover 当前任务 T-105 块
- **待用户决策**：上[需人工确认]合计 11 项（运行 #1 的 8 项全部仍在 + 本轮 3 项）
- **批间遗留（验收发现，非阻塞）**：FileIndex pathFor 断链返回 `(?)/orphan.txt/child.txt` 形态（断链项名出现在占位后，观感存疑属现行行为）；qr_scan_fixture 依赖 zxing（未装则 SKIP，直跑/ctest 均正常）
- **运行 #3 续接入口**：直接跑 `/optimize`（空参）——探查可减量（UI 域/测试域本轮已细扫，侧重 A 域新变化与降级 16 项复审）；后置批候选不变

## 运行 #3（2026-12-02）

- **运行参数**：空（续接；按 #2 续接入口减量——UI 域/测试域已细扫，聚焦余量精读与降级复审）
- **基线 commit**：`11ceb17`（运行 #2 收尾提交；护栏：工作区干净；GoodyBox 中途退出 → 03:01 重链 T-105 产物拉起 PID 30056，其后的验证继续走 build-check）
- **阶段 1 探查（两路并行）**：A′ core 余量精读（52 文件整读：ScreenCapturer/QrScanner/SmartRectDetector 全文/RapidOcrService/monitor 余量七件/translation 全域/box 三件/annotation 全域/hotkey/paths/CaptureHistoryJob）＋C′ UI 余量精读（tools 全家/五 Controller/八 Module/shared 四件/search/dsh/box 四件全读）＋降级 10 条逐条复审
- **阶段 2 主审**：✅ 做 10 条组 4 批；不做 6 条——[需人工确认+2] CaptureHistoryJob finishLabeling GUI 线程小写盘（配置类豁免口径待与 BoxCatalog::save 一并裁定）、BoxLayout snapRows/snappedRect 预留接口删否；[维持降级] 保存截图提示（反馈链已完整）/草稿拖动全屏 update（需两步配套且涉核心绘制）/玻璃圆角归档；[关闭] 三迷你窗圆角统一（C′ 实测三窗已统一 8px，达成）
- **阶段 3+4**：✅ 4 批全验收零回滚

| 批 | 内容 | 结果 |
|---|---|---|
| R3-1 | 6B 回归修复（探查 C′ 发现：空标题提示 lambda 捕获当基线，2s 内重入永久残留 → 单飞定时器+成员干净基线）＋Esc 透传（DropLineEdit onEsc 返回是否消费，非编辑态透传面板关窗）＋descLines 排版缓存（动画帧不再重复排版）＋downloader 父挂 progress（失败路径悬空回收）＋内容搜索首行自动选中（降级②复审：回车本经默认按钮生效，真缺口是选中） | ✅ 112/0/1（无新用例），X1 状态机三场景推演闭合 |
| R3-2 | core 修复：日历 12/25「圣诞夜」→「圣诞节」（被测试锁死的确定缺陷，断言同步）；IconService.retainOnly（m_cache 只增不减致内存线性增长+被裁条目重现永画占位块；BoxPanel 裁剪点联动；主线程口径三证据点复核）；SnapshotOcrPipeline.h 线程纪律注释失真修正 | ✅ 112/0/1 |
| R3-3 | 测试补强：OCR parseResponseLine/Translator extractContent/SelectionTranslator decidePoll/IconService normalizeIconAlpha 四处抽纯（可观察行为逐分支等价）+4 用例 | ✅ 116/0/1（T1 七分支等价对照表全绿） |
| R3-4 | UI 等价重构：editSheet 收编 fluentTextEditSheet（双模板逐字节——两份原模板属性顺序不同无法单模板）、日历字体族 12 处收敛 calendarContentFont、热键三链 kHotkeySpecs 表驱动（buildHotkeysPage 184→~90 行） | ✅ 116/0/1（两条 QSS 模板串逐字符 EQUAL；行尾 100% CRLF 实证） |

**全部 4 批 ✅，0 批回滚。已提交 `1555546`（2026-12-02，28 文件 +726/−288，未推送）。**

- **重链记录**：T-105 产物 03:01 重链拉起（用户托盘退出触发）；**T-106 改动未编入**，待下次托盘退出重链

## 覆盖率进度 #3

- 结构化：116 用例（#2 后 112 + 4），新增覆盖 OCR 响应行解析（code=100/101/异常码/垃圾框）、翻译响应提取（双协议缺字段口径）、划词轮询决策（四值+阈值边界）、图标 alpha 归一。仍零测试：RapidOcrService 子进程生命周期、ClipboardListener、钩子族、网络层（UpdateDownloader 收尾闸）

## 剩余待办 / 下次续接入口（#3 后）

- **待用户真机验证**：T-105 十项 + T-106 六项（handover 当前任务并档块）；已重链编入 ✅（11:39 拉起 PID 14364，合并产物 4c47d13——网页版+会话清隐+运行 #3 全编入）
- **待用户决策**：#1/#2 清单 11 项 + #3 新增 2 项（CaptureHistoryJob 小写盘口径、BoxLayout 预留接口）= 13 项
- **降级项余量**：保存截图提示/草稿拖动全屏 update/玻璃圆角归档（3 条维持）；domain_tests 拆分、F1 主链线程池化等后置批沿用
- **运行 #4 续接入口**：core 与 UI 两域余量已全部精读完毕；下轮探查建议转向 ①app 装配层与模块接线（C′ 已读但可再深挖）②7e6fc52+本笔新代码的增量复审 ③或待用户决策 13 项批复后定向施工；继续 `/optimize` 空参可跑，收益预期递减

## 运行 #4（2026-12-04）

- **运行参数**：空（续接；开工时工作区含 T-120~T-122 未提交成果 → 用户授权代提交检查点为基线）
- **基线 commit**：`4cba793`（chore(checkpoint) T-120~T-122 成果入册，54 文件 +3540/−704；GoodyBox.exe 生产实例全程在跑 → C++ 验证一律走 build-check 旁路，P-080/P-101 纪律全程生效）
- **增量界定**：1555546（运行 #3 收尾）..4cba793 ≈ 90 提交、143 文件 +18340/−4493——**GAH 子系统（gah/ TS 全量）与 T-109~T-122 全部为未审新代码**；探查 A（功能+代码 36 条，gah/src 4130 行 32 文件整读）＋探查 B（测试+文档+UI 24 条；vitest 实测 108 绿、ctest 116 绿、build-check 过期增量重建后绿、handover 三板块超预算、README 八处失真、双端 UI 八项体检）并行
- **阶段 2 主审**：36+24 条过滤为 9 修改批+补丁批+主档批；批 4、批 7 各一次返工后复验通过；0 批回滚

| 批 | 内容 | 结果 |
|---|---|---|
| 1 | 测试保护网（TS）：provider 思考强度矩阵+400/422 剥离降级、gateway T-120 管理面 CRUD+上限 20 真触发、loop toolEnabled、config 旧形迁移、别名/契约+**跨语言镜像防漂移**（正则提取 McpModules.cpp 对照 modules.ts） | ✅ 108→131 绿，零实现改动，无 skip/bug |
| 2 | GAH 数据完整性：冷回填覆写 reply→insertIfAbsent 仅缺才插（终态不下沉）；runChat 补 failed 收口（对称 wake 链）；JSONL 追加并发乱序→appendFileSync（obs 先例） | ✅ 136 绿；+5 用例含真子进程集成（chat-finalize） |
| 3 | GAH 稳健+安全十修：config 坏档兜底；events 4000 截断+pruneEvents 30 天保留（主审代决）；MCP 子进程死亡感知（onclose 先于 connect+身份短路+单飞补拉）；**自定义 server 环境白名单**（buildCustomServerEnv 七键，内置九模块不受影响）；shell 超时 taskkill 杀树+stdin ignore；压缩轮 AbortSignal.timeout；重试退避可中断；**grep worker 化**（Node24 直载 .ts 实测可行，10s 预算 terminate）；webstate 500ms 缓存+写失效 | ✅ 151 绿；+15 用例（含杀树 CIM 查证、真 sidecar 集成） |
| 4 | C++ 修复八项+返工：队列摘要字段错读（deliverAtMs→nextAttemptMs）+O-1 返工补读路径（gahHome→agentDataDir 与写入方同源，计数抽 AgentHarness::queueCounts 纯函数）；孤儿收口杀前验映像名（pidIsNode）；TodoProposal QSaveFile+.bad 留证；locateTodo 去重单一出口；ai 可见过滤五处收口 visibleItems；导出滤 ai+导入剥标记（主审代决）；deadCount 死变量；提案冷却到期补弹（单飞+走既有防抖） | ✅ ctest 116→119 槽；返工一次（O-1）复验通过 |
| 5 | gateway 注册表化：620 行 if-链→43 条路由表+通用分发器（bodyLimit 逐条显式化）；token 比较改 timingSafeEqual；safeName 加固（`:`/保留名）；既有测试零改动作等价基准 | ✅ 154 绿；+3 用例；既有裸奔端点错误路径收敛为 400（缺陷收敛非回归） |
| 6 | main.ts 按域拆分：1022→647 行，admin/ 五模块（webstate/overrides/contextAdmin/mcpAdmin/providerAdmin），依赖单向；safeName 收敛到加固版；drainPromise_PENDING 死代码删 | ✅ 154 绿零测试改动；32 字段 handlers 逐名比对一致 |
| 7 | 网页 UI 八项：开关 160ms 过渡+translateX+reduced-motion；hex 保值收编 17→5 行（返工一次：3 处收编即变色→--err-strong/--code-bg 保值 token 复验通过）；主按钮对比度 2.97→4.63:1（--accent-strong 精算达标）；850ms 弹簧豁免留痕；retireView reduced-motion 早退；自定义任务失败 ctStatus 反馈；tablist 方向键导航；saveProvider 去重 | ✅ 154 绿；node --check 过；冒烟 200+进程收净 |
| 8 | 原生 UI：ManualCommandCard 六处 hex 收编 Fluent token（新增 accentAmber=#E8A33D 保值）；ElasticNavIndicator m_accent/m_barLeft 每帧缓存+滚动预防接线；视觉参数零改动 | ✅ ctest 119 绿；--clean-full 重编 0 代码警告 |
| 9 | README 失真修正 11 处：MCP 九模块口径×3、目录树补 gah//agentharness、GAH 七栏目+CRON、Ctrl+G、设置导航 8 项、智能体两行（提案制+模型 API 网页唯一真源）、日历行直读+提案、架构图 10 模块、翻译页四行合一、1+9 进程拓扑、使用指南两行 | ✅ 独立验收逐条对照代码吻合 |
| 补丁 | 代码侧 6 处「三视图/四视图」旧文案（含 2 处 UI 可见：热键卡 desc、对话入口卡描述） | ✅ src/ 全树零命中；119 绿 |
| 10 | handover 压实+快照刷新（主档亲自）：四验证块归档两册、P-089~099 归档、台账 34 旧行剪 ledger-arch、快照十三处、P-113~115 补编、T-123 入档 | ✅ 本册即产物 |

- **测试基线**：vitest 108→154（批1 +23 / 批2 +5 / 批3 +15 / 批5 +3）；ctest 116→119 槽（批 4 +3；QtTest Totals 含 2 自动槽，槽函数 117）

## 主审过滤记录 #4（登记不做/待用户决策）

- [需人工确认→待用户决策·新 3 项] ①shell 工具默认放行无审批卡片（蓝图 §7.3 明示取舍+AGENTS.md 双禁令兜底；候选：桌面审批卡片/网页公示）②DSH 清场 PowerShell 全盘扫 @deepseek-ai 标记即杀（候选：父链/家目录过滤或一次性化）③自定义 CRON 错过分钟不补跑的网页口径注明（与 C++ 三件套明示口径一致，补文案即可）
- [反过度设计降级] 核心五件工具 if-链注册表化（5 条在「两行 if」边界）；模块目录/别名跨语言镜像改单一资源（以批 1 跨语言一致性测试替代）
- [沿用登记] 待用户决策累计 16 项（#1/#2 的 11 项+#3 的 2 项+本轮 3 项）；旧坑 P-093/P-099 体例超行（旧条目不改写）；UI 纯逻辑抽测（ElasticNavIndicator 弹簧/TodoProposalDialog badge）后置

## 覆盖率进度 #4

- 结构化：154 vitest 用例新增覆盖——provider thinking 逐商矩阵与剥离降级、gateway 43 路由完整性+T-120 管理面、loop toolEnabled、config 迁移、跨语言镜像、冷回填/终态保持、chat failed 收口（真子进程）、JSONL 并发序（百次交错）、events 截断/保留期、MCP 环境白名单矩阵+死亡感知（真 stdio）、shell 杀树（CIM 查证）/stdin、grep 病态正则限时（真指数模式）、压缩轮超时（真 abort 口径）、可中断退避（计时）、webstate 写后读（真 sidecar）、queueCounts、可见过滤与导出导入 ai 口径。ctest +3：queueCounts、visibleFilter、exportImportAi
- 工具化：OpenCppCoverage 仍未安装（禁自装），行覆盖不可量化

## 剩余待办 / 下次续接入口（#4 后）

- **待用户**：①~~工作树提交确认~~已办（用户令「推送」，见运行后记）②真机验证清单见 handover 当前任务 T-123 块（网页八项观感/设置页弹性条与新文案/导出无 ai/队列摘要计数恢复/提案补弹）③~~生产重链与侧车重启~~已办（23:32 重链+拉起，余真机观察）
- **待用户决策**：16 项（清单见上与 #1/#2/#3 沿用项）
- **批间遗留**：无阻塞（O-1 读路径、O-3 注释、三视图旧文案均已在批内闭环；O-2 计数口径随本档压实统一）
- **运行 #5 续接入口**：gah/ 与 core/UI 增量本轮已全量精读+整改，收益预期显著递减；下轮建议 ①本轮改动的增量复审 ②16 项待决策批复后定向施工 ③覆盖率工具授权后补基线；或待新功能批次后再跑

- **运行后记（2026-12-04 22:4x）**：用户令「推送」——单笔提交 `d4ba4ca`（运行 #4 全部改动 57 文件，含文档批）连同基线检查点 `4cba793` 推上 origin/master（82d88b7..d4ba4ca，走代理）；handover 口径已随改（头部/当前状态/T-123 块/台账行）。生产重链与侧车重启待办不变（见 handover T-123 块）。
- **运行后记二（2026-12-04 23:3x）**：用户托盘退出后生产重链——exe 23:31>最后提交 23:27（P-103 口径，0 代码警告），九模块 exe 同批重链；拉起 PID 18428，侧车 node 36592 随启=TS 改动生产生效。运行 #4 全部改动已上线生产。

## 运行 #5（2026-12-05 ~ 12-06）

- **运行参数**：空（续接；台账 #4 续接入口「收益递减」口径）；**新增用户报修 bug 一枚**（F1 后未拖选且预选框未现时 Esc 无响应，开始菜单/自家界面高发）——用户令「等子代理回来之后一并做」，因探查未取证到复现现场，按「取证前不凭推测改」处理，探针就绪待用户复现（见剩余待办）
- **基线 commit**：`8a4b1d4`（T-125 根修，master，工作区干净）；探查期生产实例随 explorer 崩溃静默退出（P-105 二次实锤），23:5x 重新拉起（PID 28224+侧车 2340）→ 全程 C++ 验证走 build-check 旁路
- **执行纪律**：用户令「子代理只需发一个」→ 探索单代理四域（功能/代码/测试/文档/UI），逐批修改/验收代理串行；探查代理三次被模型服务中断（繁忙/余额不足），基线取证已落盘后续跑完成
- **阶段 0**：✅ git 护栏过；台账续接（无中断批）；需求单 requirements/20261205-optimize-run5.md
- **阶段 1 探查**（单代理，报告四部分）：基线 tsc 干净/vitest 154/构建 0 警告/ctest 119 无跳过/zxing enabled；优化点清单——高置信缺陷 2（R5-08/R5-09）、坏档留证 2、防御加固 5、测试缺口 8（R5-T01~T08）、文档失真 15、UI 域零新缺陷（批 7/8+T-125 全落位正确）；主审亲复核 R5-08（链条闭合：shutdownSidecar 撤五槽+SettingsDialog 判空守卫=一次性开关）与 R5-09（DB 层字符串切片→非法 JSON→/run-events 400）均坐实
- **阶段 2 主审过滤**：优化点组五批（见下表）；不做/待用户决策——R5-07 白名单扩 USERPROFILE 族（安全面不代决）、R5-10 死信出口（产品取舍）、R5-T07 admin 分支盘点（需清单）、R5-T08 drain 状态机（体量大收益推测）、覆盖率 provider 安装（代理端口 17890 不通，装 @vitest/coverage-v8 需用户开代理/授权）；16 项沿用待决策状态不变
- **阶段 3+4**：✅ 五批「修改→独立验收」全过零回滚；验收方法学亮点：增量构建空真陷阱（-t:Rebuild 强编坐实）、capValue 新旧实现 21 样本逐字节对拍、新用例逐条「实现回退会红」反证、坏档口径 8 输入新旧对照、wake 集成 flaky 评估（低，可进 CI）

| 批 | 内容 | 结果 |
|---|---|---|
| A | R5-08 GahModule 拆 revokeSlots（槽撤销仅 shutdown 反装配路径，总开关关停不撤槽）；R5-09 events 截断前移对象级（capValue 提取 util/cap.ts，obs 同源；DB 层只守「不产非法 JSON」底线；存量坏行读回标 [损坏]） | ✅ vitest 156/ctest 119；验收含 Rebuild 强编+等价对拍 21/21 |
| B | R5-02 loadInboxDocument（agentharness 唯一 IO 例外，坏档 .bad 留证只留最近一份，{} /[] 豁免；失真注释修正）；R5-03 GAH config.json 坏档 rename .bad 再回默认 | ✅ vitest 159/ctest 120；验收含 8 输入口径对照+双端 .bad 时序推演；发现 migrateProviderFromIni 窄路径缺口→批 C |
| C | 七工单：R5-04 shell 杀树守卫（直子已退不发杀，对齐 pidIsNode）；R5-11 safeName 拒控制符/尾点尾空格/纯空白；R5-12 readBody 超限 pause+reject（400 结构化可达）；R5-05 countReview 纯函数收编；R5-06 死 if 删；三注释失真；migrateProviderFromIni 坏档 .bad（批 B 验收发现） | ✅ vitest 162/ctest 121；主审亲修两处注释错号（R5-05→R5-04、撤 R5-07 撞号），验收补全库编号审计 |
| D | 测试网六工单（纯测试零实现改动）：wake 全链真子进程集成（失败收口三消费面）、writeOutboxFailure 单测、shell ENOENT/grep finish 重入/webstate 写失效、provider abort 注入+访问器、CRON 双端镜像、gateway /run-events 真库路由 | ✅ vitest 174/ctest 122；主审收口四项非阻塞（镜像清单加宽 9+13 双侧实跑绿——期间镜像测试当场抓到主审自己的清单笔误 1-30/5 缺段、wake 临时目录清理、行尾统一） |
| E | README 四处（zxing 默认应装口径/构建双警示+旁路树/Node≥24+npm install/简介补智能体管家）+三份历史文档状态横幅（架构计划/DSH 蓝图/T-074 验收手册） | ✅ 主审亲自验收（+24/-7，事实逐条对照代码） |

- **测试基线**：vitest 154→**174**（批 A +2/批 B +3/批 C +3/批 D +12）；ctest 119→**122 槽**（批 B +1/批 C +1/批 D +1；含 2 自动槽口径同前）；tsc 全程干净；构建 0 代码警告
- **handover 合规修正（主档亲自，随收官）**：快照五处（gah 唯一运行时依赖 MCP SDK/模块七→十/GOODYBOX_BUILD_TESTS 变量名/7897 失效注解删/Python 3.14）+当前状态段重写；T-126 入档；当前任务补维护者行+T-126 块；踩坑区 P-105 追加二次实锤、P-117/P-118 标题改已修、P-106 补原因行、索引行归位修排序断裂；候选表误入台账行清出；台账并行拆格+指针收敛+断档注记（T-117 全库考证零命中=跳号）

## 主审过滤记录 #5（登记不做/待用户决策）

- [需人工确认·新] R5-07 自定义 server 环境白名单扩 USERPROFILE/APPDATA/LOCALAPPDATA/HOMEDRIVE/HOMEPATH（npx/uvx 型 server 或需，安全面权衡）；R5-10 死信仅托盘角标无查看/重试出口（200 条上限挤旧）；R5-T07 admin 四模块处理器未锁分支盘点；grep finish 重入用例与 shell 守卫用例均属「现状锁定」不具回归判定力（注释已如实）——若要真锁需 mock/注入面改造
- [沿用·待用户决策累计 16 项不变] 见 #1~#4 过滤记录；[降级] R5-T08 AgentInboxModule drain 状态机模块级测试（框架投入大）；覆盖率工具化基线（OpenCppCoverage 与 vitest coverage provider 均待授权/代理）
- [新坑登记] P-105 二次实锤（12-05 22:10 explorer c0000409 + GoodyBox 零痕迹退出）——候修 T-081 优先级建议上调

## 覆盖率进度 #5

- 结构化：vitest 174（+20）新增覆盖——wake 失败全链（真子进程）、writeOutboxFailure、shell ENOENT 与杀树守卫现状、grep finish 重入、webstate 写失效、provider 可中断退避/sleep reject/访问器、CRON 双端镜像 22 条（合法 9+非法 13）、gateway /run-events 真库路由、events 超限往返与坏行容错、config/inbox 坏档 .bad、queueCounts/countReview。ctest 122（+3：inboxBadDocEvidence/countReview/cronMirror）
- 工具化：NODE_V8_COVERAGE 临时口径实测不可用作基线（Vite 转换致 URL 归属失败，仅 grepWorker.ts 一文件可见 88.1%）——vitest coverage provider 待装（#5 过滤记录）

## 剩余待办 / 下次续接入口（#5 后）

- **待用户**：①~~工作树提交确认~~已办（用户令「提交」：单笔 49c9120，34 文件 +1247/−123，未推送待令）②托盘退出重链生产（C++ 批 A/B/C 编入 exe，侧车随启吃 TS 批 A/B/C/D）③Esc bug 复现取证（探针 temp_scripts/script_20261205_205800_capture_esc_probe.py 只读采样；操作：Win 开始菜单→F1→不动→Esc，约 30 秒）④真机验证：GAH 总开关关→再开恢复、网页动态页超长 run 可打开、P-118 设置页配色目验（沿 T-125 待办）
- **待用户决策**：#5 新 4 项（白名单/死信出口/admin 盘点/用例判定力改造）+ 沿用 16 项
- **下次续接入口**（「运行 #6」编号已由 12-08 并行线占用，见文末运行 #6 节）：批 A~D 增量已是全量精读+整改+测试锁定；下轮建议 ①Esc bug 修复批（取证后）②待决策清单批复后定向施工 ③覆盖率工具授权后补基线 ④或待新功能批次后再跑
- **运行后记（2026-12-06 01:1x）**：主审收官入档（本节+handover T-126）；全量终验 vitest 174 / ctest 122 / 构建 0 代码警告（build-check）；生产实例 28224+2340 在跑（未编入本轮改动）。
- **运行后记二（2026-12-06 01:3x）**：用户令「提交」——单笔 `49c9120`（34 文件 +1247/−123，含文档批与需求单）落 master，**未推送**；handover/ledger 口径已随改（当前状态/T-126 块/台账行/待办①）。
## 运行 #6（2026-12-08，511602f 基线并行线；原编号「运行 #5」撞号改入）

> 并行说明：本节在另一会话基于 511602f 独立完成（当时未含远端 T-125~T-127），12-08 合并时与 T-126「运行 #5」撞号——T-124→T-128、P-116→P-123、节号 #5→#6；批内文字保持原口径。

- **运行参数**：空（续接；按 #4 续接入口①③——#4 自身改动增量复审＋app 装配层深挖＋少审区域＋测试/文档/UI 三域复核）
- **基线 commit**：`511602f`（T-123 收官 docs 提交；本线独立时点生产 GoodyBox 全程在跑 → C++ 验证一律 build-check 旁路）
- **阶段 1 探查（两路并行）**：A（功能+代码 12 条：#4 增量复审=路由表逐条等价/十修边角无漏/批 4 无同类漏网；真增量风险集中在 gateway headersSent 与 contextAdmin void append 两处错误路径最后防线；装配层组合根干净；pack_gah_runtime.py 缺失=唯一中级流程缺口）＋B（测试文档 UI 16 条：基线复证 vitest 154/ctest 119；handover 合规项；README 数据路径两级失真；网页 statusStrip 孤儿「加载中」等）
- **阶段 2 主审**：28 条过滤为 7 修改批+主档批；批 7 一次返工复验通过；0 批回滚

| 批 | 内容 | 结果 |
|---|---|---|
| 1 | 测试保护网 C++：RapidOcrService 空闲回收/崩溃重启决策、ClipboardListener 防抖调度/补拍决策、UpdateDownloader 文案映射/残包判定抽纯 +9 用例；McpModules 分帧按退做条款判空集（分帧在 std::getline 库内，验收确认成立） | ✅ ctest 119→128 |
| 2 | GAH 稳健安全六修：gateway 分发器 headersSent 收口+IIFE 兜底（写头后抛不再崩侧车）；contextAdmin 两处 void append 补 .catch；webstate tmp+rename 原子写；AGENTS.md 32KB 截断统一字节口径（truncateUtf8Bytes：CJK 超限 ~96KB→≤32KB+标记，ASCII 不变）；env 白名单 7→14 键（主审代决①）；fs write/str_replace 2MB 上限 | ✅ vitest 154→166 |
| 3 | GAH 行为闭环二修：tool-call 事件先发后执行（长工具时间线在飞可见；obs 按条数计数不受影响已证）；gateway close 补 closeAllConnections（SSE 在册时信号关停秒退） | ✅ vitest 166→168 |
| 4 | C++ 修复与文案五项：GahModule 孤儿收口加命令行核验（主审代决②：指纹与启动参数同源，不命中不杀）；AgentInbox 200 上限淘汰序（终态最旧优先→pending 兜底+托盘气泡）；DSH 清场一次性标记；calendar_hook 日志 1MB 截断；关于框「Ctrl+G 智能体网页」+GAH 管家、弹性条豁免注释 | ✅ ctest 128→132 |
| 5 | 网页 UI 四项：撤收件箱恒「加载中…」孤儿面板（随 T-115 撤面板决策）；自定义 server 空 args 客户端+服务端双闸；--err-border 保值收编；三类按钮 :active 按压回弹 | ✅ vitest 168→170 |
| 6 | 打包发版链：新建 scripts/pack_gah_runtime.py（gahSourceRoot/gahNodeExe 三级契约对齐）；iss 摘 WebView2 死路径+[Code] 段与 dsh_poc 遗物、版本 #ifndef 单源（ISCC 实编验证）；README 构建段登记 | ✅ ISCC 双编译成功；dist 验证产物已删 |
| 7 | 文档失真：README 数据路径补两级 GoodyBox；两 design 文档头部 T-104 退役注记（正文零改动） | ✅（返工 1 轮：行尾转回 CRLF） |
| 主档 | handover P-106 归档去向（本线实情报「可观测性批次无独立 T 号」——本库 #5 线已补原因行，合并时本线同名修正放弃）、坑区指针归位、头部刷新 | ✅ 主控亲自 |

- **测试基线（本线独立时点）**：vitest 154→170（批 2 +12 / 批 3 +2 / 批 5 +2）；ctest 119→132 槽（批 1 +9 / 批 4 +4）
- **合并后基线（12-08 实测）**：vitest **238**（30 文件）/ ctest **137** 槽 / tsc 干净 / 构建 0 代码警告——恰为两线并集（222+16 / 124+13），零用例重叠

## 主审过滤记录 #6（登记不做/待用户决策）

- [需人工确认→主审代决 2 项] ①自定义 server env 白名单补 7 身份键（USERPROFILE/HOMEDRIVE/HOMEPATH/LOCALAPPDATA/APPDATA/PROGRAMFILES/PROGRAMDATA——均非机密标准路径变量；凭据类照拒）②GahModule 孤儿收口命令行核验（查询失败/超时/不命中一律跳过不杀，宁可不收）。用户可否决，改动面小。
- [产品口径代决] 收件箱 statusStrip 撤除而非接线 /runtime——T-115 已有意撤运行时面板，接线属回退产品决策。
- [只留证不施工] domain_tests.cpp 单文件继续堆叠（本线 +13 尾部追加）——拆分维持后置批。
- [沿用] 待用户决策 20 项（#1~#4 沉淀 16 + 本库 #5 线新 4；本运行无新增）；T-123 遗留候选「DSH 清场扫描收窄」已由本运行批 4 一次性化落地（闭环）
- [合并勘误] 本线探查 B 曾建议 P-106 补链 T-123——实情为「可观测性批次无独立 T 号」，且 #5 线已补原因行，合并时本线同名修正放弃

## 覆盖率进度 #6（本线增量；合并后全貌以 #5 节为权威）

- 结构化：ctest +13 槽——OCR 空闲回收/崩溃重启决策、剪贴板防抖调度与补拍、更新下载文案映射与残包判定（±1 字节边界）、收件表淘汰序三态、DSH sweep 一次性判定；vitest +16——gateway 写头后抛收口与未写头 400、contextAdmin 落账兜底、webstate 原子写形态、truncateUtf8Bytes 字节边界（CJK/emoji/恰界）、env 白名单 14 键+凭据拒、fs 写入上限边界、tool-call 时序与载荷锁定、SSE 在册关停、空 args 双闸
- 工具化：OpenCppCoverage 仍未安装（禁自装），行覆盖不可量化

## 批间遗留 / 观察（非阻塞）

- gateway IIFE `.catch(() => {})` 静默兜底（仅拦 catch 块自身异常）；求全可改留痕版
- 本线 README 工作副本曾整文件写成 LF（返工转回 CRLF）——MSYS grep 行尾假读数教训与 P-123 同族留痕

## 剩余待办 / 下次续接入口（#6 后）

- **待用户**：①托盘退出串行重链+拉起（两线 C++ 一并编入，清单见 handover T-128 块）②真机目验清单见 handover T-128 块 ③发版提醒：ISCC 前先跑 scripts/pack_gah_runtime.py（dist 无有效 0.6.1 包）
- **下次续接**：以 #5 节续接建议为准（Esc bug 修复批优先），叠加本线遗留（gateway .catch 留痕版等）；覆盖率工具授权后补基线
- **运行后记（2026-12-08 18:3x）**：用户令「推送到远程」——合并提交 `66eaee7` 推上 origin/master（4864464..66eaee7，走代理 17890）；handover 口径已随改。两线全部改动入库：T-124→T-128 七批+T-125~T-127。

## 运行记录 #7（2026-12-14，三应用优化·desktop 批，基线 `e3a41d3`）

> 范围：desktop 全域（测试保护网→代码→功能→UI→文档）；mobile/server 批次见各自仓台账。全部改动未提交，待用户提交。

### 基线（探查实测）

- vitest **238**（30 文件）/ ctest Totals **149**（147 槽，12-08 基线零漂移复证）；行覆盖率不可量化（OpenCppCoverage 未装，禁自装，口径沿用）
- 续接核对：#5「Esc bug 优先」仍成立；「托盘退出串行重链」已失效（被 T-148 v0.8.0 发版覆盖）；P-122 API key 解析序、ensureMeta 死标记、DSH 死代码、domain_tests 堆叠（5415 行/147 槽）等沿用项逐条复核仍有效

### 批次（D1-D7，全部验收通过，零回滚）

| 批 | 内容 | 结果 |
|---|---|---|
| D1 | tests/domain_tests.cpp 5415 行单类拆 13 域 TU＋main.cpp＋test_common.h（目标名/ctest 入口不变） | ✅ 147 槽逐名守恒，验收全量逐字节保真复核；Totals 口径 149→173（13 类×2 自动槽，算术必然） |
| D2 | 死代码退役：DshDesktopSetupService 699 行（两文件＋CMake＋测试槽＋Paths::dshSetupDir）＋ActivityStore::ensureMeta/meta.json 死标记（三语言零消费实证）；design 文档加退役注记 | ✅ 槽 147→146；grep 五符号零残留 |
| D3 | 测试保护网：ExternalSyncWatcher/CrashReporter/GlobalHotKey/SmartRectDetector 抽纯＋11 槽；gah authError 降级矩阵＋dream/prompts 关键段锁定 8 用例 | ✅ ctest 172→**183**；vitest 238→**246**；抽纯等价逐文件复核 |
| D4 | C++ 修复：Esc 激活护栏（focusWindow 判定＋重试＋AttachThreadInput 兜底＋四元组留痕，成功路径零变化）；日历导入 .bak＋确认弹窗（含 ensureStoreLoaded 等 3 项代决，已注释留痕）；设置页服务器地址三态校验；SyncModule 登录/注册去重（handleAuthSuccess）；writeUiThemeFile QSaveFile 原子写；smartRectResultStale 接线；AppServices 线程口径注释 | ✅ 183/183；Esc 真机验证留用户 |
| D5 | gah 修复：P-122 API key 解析序对调（config.json 优先，env 兜底）；gateway .catch 留痕；MCP initialize version 实化（GOODYBOX_VERSION，根 CMake 补 mcpserver 目标 PRIVATE 定义）；网页 err/ok 语义色接入；--code-bg 注释失真修正；reduced-motion 补滚动归零；--dim #767676；CRON tooltip 补齐 | ✅ tsc 净＋vitest 246＋183/183；验收曾因叠加 hunk 归属误判"不通过"，主审裁定（该 hunk 属 D4 已验收项）后通过 |
| D6 | 桌面 UI：motion::windowIn 接入 5 浮层（秒搜/指令卡/同步三弹窗，全应用 7 处）；ToggleSwitch isDown 按压档（accentPressed/ctrlPressed）；圆角字号归刻度（10→8/13→12/15→14；"按钮 5px→4"无对象——现值已 4px）；TodoAlertDialog meta 行 token 归位；关于框 fluent chrome（最低限度，未自绘重写） | ✅ clean 重建 0 编译警告＋183/183 |
| D7 | README 失真修正：设置导航 8→9 项实序、四方向配色名（墨玉/松烟/云白/暖沙→宣纸墨朱/松烟青瓷/黛夜鎏金/暮山紫）、theming 八套口径、GitHub 更新令牌卡、RapidOCR 53MB 实测、待办自动管理死行删除（setDshTodoAutoManage 零调用实证）、快捷键页引用改通用、内置任务"三条→两件套"口径（含 :260 一处返工） | ✅ 返工 1 轮（单行）后复核闭环 |

**总结：7/7 批验收通过，零回滚；返工 1 轮（D7 单行）。** 全部批次"改动前行为清单"零缺失。

### 主审过滤记录 #7（登记不做/待用户）

- [待用户] 更新包哈希校验（需发版链配套：Release body 约定 sha512 或 .sha512 资产）；box_add 目录校验口径；凭据 DPAPI 迁移；agent 死信查看/重投出口；shell/fs/grep 审批卡片；monitor/ocrSnapshot 默认值；日历 warmAccent→方向 accentAmber 语义色统一（避免无请示视觉变更）
- [缓] main.ts main() 810 行再拆（方案：tools 装配/gateway 接线/schedule-dream 三类子装配函数，handlers 逐名比对作等价基准）——本轮裁定不动，方案留档
- [缓] ManualCommandCard 输入框 13px/徽标 6px 圆角、SearchWindow 输入框 8px 圆角游离刻度；CaptureWindow 草稿拖动全量 update（红线 4，需真机验证批）；CaptureHistoryJob GUI 线程小写盘口径裁决；domain_monitor 槽名 meta_preserved 名不副实（如做改名批一并处理）；mcpHandleFrame 生产孤儿仅测试消费（保留）
- [待用户·沿续] #1~#6 沉淀项以各节为准；本轮无新增代决未声明项（D4 三项代决均已注释留痕）
- [已闭环] Esc bug：护栏＋可观测落地（根治待真机取证）；gateway .catch 留痕版；P-122 解析序；DSH 清场一次性标记（前轮）确认保留

### 覆盖率进度 #7

- 结构化：ctest 槽 147→**157**（D2 -1 dsh、D3 +11：ExternalSyncWatcher 防抖/派发矩阵、CrashReporter 路径组合/开关矩阵、热键注册修饰/冲突/存活匹配/自动重复、SmartRect 校验/包含/代次/换算）；vitest 238→**246**（authError 降级矩阵 4＋dream/prompts 关键段 4）
- 工具化：OpenCppCoverage 仍未安装（禁自装），行覆盖不可量化——沿用
- 质量结构：domain_tests 13 域 TU 化（增量编译/失败定位就绪）；gah 测试 32 文件

### 待用户 / 下次续接入口（#7 后）

- **待用户**：①Esc 护栏真机复现验证（探针 temp_scripts/script_20261205_205800_capture_esc_probe.py 就绪；开始菜单高发场景复现 30 秒）②D6 UI 目验：浮层入场动效/开关按压态/关于框深色 ③上节"待用户"清单 ④发版提醒沿用（ISCC 前跑 scripts/pack_gah_runtime.py）
- **下次续接**：main.ts 拆分批（方案已留档）优先；ManualCommandCard/SearchWindow 游离刻度收口；#5 节遗留与 R5-T08 drain 状态机测试；覆盖率工具授权后补基线
