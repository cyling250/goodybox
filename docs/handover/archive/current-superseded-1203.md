# 当前任务归档：12-02~12-03 已被后续事件覆盖的验证块（2026-12-04 运行 #4 压实剪入，原文未改写）

## GAH 可观测性批次 + v0.6.1 发版（终态见 v0.6.1 Release 与 T-116~T-122 交接）

**GAH 可观测性批次 + v0.6.1 正式发版（已完成，Release 已上线）**
- 目标：web 一站式看收件表/三件套频率内容报错/工具调用明细；「大模型 API」设置归位智能体页（用户质疑「key 凭什么在翻译页」）
- 已完成：①gah/src/obs/obs.ts 新模块——feed 事件 JSONL 落盘（obs/ 目录，2MB 单代轮转）+ 工具统计（`错误：` 前缀口径）+ 三件套调度统计（scheduleKind 措辞判别）+ 重启回放重建；②gateway `GET /inbox`（wake 队列镜像，文本 4000 截断）/`GET /obs`（快照）+ `/events?replay=0`；③web 四视图：新增收件箱 tab（来源/状态/全文 `<details>` 展开）、动态页双统计表（15s 轻刷新）+ 事件行点击展开全文；④三件套 run 失败写 outbox `失败-<kind>-<runId8>.md` → 桌面 AgentOutboxModule 托盘气泡（成功静默，main.ts catch 块）；⑤C++：apiGroup 整组自 buildTranslatePage 移驻 buildGoodyPage 顶部（存储键不动零迁移），keyCard/gahKeepCard 文案改主家口径，「三视图」→「四视图」两处
- 验证：vitest 82 绿（+9：obs 6 + gateway 3）+ tsc 干净；C++ Release 构建 + domain_tests 绿；test key（用户提供 DeepSeek）起临时 GAH_HOME 冒烟实例——真实 run 调 goodybox_system_info → /obs tools 计数 1、calls 带全参数结果、events.jsonl 7 行落盘、/events?replay=0 零回放
- 待办：①web 实机浏览器过一遍四视图（用户侧）；②失败气泡真机触发待演练（同 A6）；③0.5.1 装机用户更新提示路径待真机确认（UpdateChecker 指向 /releases/latest，v0.6.1 已就位）
- **GAH 随包分发补口（5fd7bed 已推，用户令「那不得修复吗」）**：此前安装包不带 gah/，装机后智能体起不来（发布级缺口）。GahModule::gahNodeExe 三级解析（GOODYBOX_GAH_NODE > appDir/gah-node/node.exe > PATH）+ temp_scripts/script_20261203_010916_pack_gah_runtime.py 铺装（gah 源+生产依赖 24MB + Node24 89MB）；真机实证侧车走随包 node；包 71→94MB，ISCC 日志核验 gah/web/node_modules/gah-node 全入包。**教训：`| tail` 会吞构建失败退出码（P-106），构建锁 exe 需先 --quit（P-075 同型）**
- **v0.6.1 发版（321a29d 已推，Release 已上线）**：v0.6.0 标签在 9b048bd 旧提交（11-29，GAH 之前）——不改写公开历史，升版 0.6.1（CMakeLists+iss）。发布经 temp_scripts/script_20261203_011800_gh_release.py（gh CLI 未装，走 API；token 经 git credential fill 仅内存用）：Release id 466649250，资产 97,976,742B，API 核验 tag=v0.6.1/draft=false/asset uploaded
- 运行位：GoodyBox 0.6.1 重启实例 + 侧车 PID 19900（gah-node/node.exe 跑 repo gah——随包 node 真机生效）；安装包 `dist/GoodyBox-Setup-0.6.1-20261203_0117.exe`（0.6.0 旧包已按纪律删）

## 真机一周观察期（后续事件均已结算进历史任务）

**真机一周观察期（T-108 M3 收官后进入，2026-12-02 起；GAH 全里程碑 M0~M3 已落地，DSH 已退役）**
- **观察期事件三终验（12-03 17:01）**：修复后首个整点批次全链真数据通过——activity_daily 传 2026-12-03（零幻觉）、agent 从活动推断新增 3 条代办+标记完成「给龙老师庆祝生日」、日报 2686B 落盘（daily/2026-12-03.md）→日历有记录；P-107/P-108/P-109 三连修复闭环
- **观察期事件三（12-03 16:0x）**：用户报「监控开了但日历星期四无【有记录】」——取证链：监控正常在录（今日 textlog 133K）→ P-108 时钟已注入但模型仍传 2026-02-14（P-109 历史污染主导）→ 修复=三件套 prompt 字面日期注入+中毒时间线归档重开；17:01 整点后台验证中
- **观察期事件二（12-03 10:2x，11:00 生产确认）**：定时归纳 wake 报 tool 消息协议 400——压缩基线带毒（P-107），三层修复+副本治愈验证；**11:00 整点批次生产实锤 2/2 done 零错误**（wake.jsonl 折叠核验），每小时任务恢复；GAH 21000 带修复运行
- **观察期事件（22:26）**：Explorer 外壳崩溃重启（WER 实锤）+ GoodyBox 静默退出（P-105，根因未定，退出路径已加行车记录仪）——已重启恢复服务（GoodyBox PID 24056/GAH 31952），再发生按留痕定位
- **A1~A6 验收对照**：A1 会话垃圾归零 ✅（结构性满足——GAH 单时间线+分集，无会话爆炸面，待一周窗口确认）；A2 跨轮接续 ✅（MEMORY.md/主题文件/压缩 checkpoint，待一周窗口确认）；A3 follow-up ✅（schedule_wake durable 延迟投递，真机全链实证）；A4 围栏 ✅（fs 工具层围栏+审批白名单，测试锁定；OS ACL 后置）；A5 手动卡 ✅ 链路实证（收件表→排空→响应<60s；卡 UI 待用户 Ctrl+Alt+G 实按）；A6 ⚠️ 退避/死信判定=domain_tests 锁定，真机死信场景未演练
- **性能红线自查（perf_baseline 17:0x 两轮）**：启动 361~441ms（历史 54~66ms——增量来自 T-093 秒搜与 M2 新模块，功能性增长无红线条款）；主进程 969MB（T-093 五卷秒搜内存索引 ~650MB 功能性常驻+基线 35MB，非泄漏）；OCR 子进程 0（懒启动未用）；拍回调全部毫秒级（排空/调度/看门狗均为进程快照+小文档，网络全异步 QNAM）
- **用户知情权批次 ✅（2026-12-02 18:0x，用户问「记忆为空+在哪看工作状态」驱动）**：①memory 种子仅缺才建（自我定位+看板指引，真机落盘实证——治「记忆为空」第一印象，已有记忆永不触碰）；②gateway `GET /status` 状态看板（队列/排定/下次唤醒/任务分态/挂起提问/记忆行数/model，鉴权口径同源）+三视图动态页状态条 5s 轮询；③manual/answer 源 run 完成自动写 outbox 回复→托盘气泡（手动卡闭环：派活回执→干完回复合达，不用守网页）；④设置页状态行扩展「队列 N · 排定 M · 待确认 K」（读 GAH 家小文件 30s 缓存）。vitest 65 绿
- **待用户逐项**：①一周内日常使用观察 A1/A2（会话垃圾=0、跨轮「昨天说的」接得住）；②Ctrl+Alt+G 手动卡实按派活；③Ctrl+G / 设置页智能体「打开」进三视图聊天；④对管家说「两小时后提醒我××」验证 follow-up；⑤（可选）开启活动监控后看日报落盘；⑥若需 GLM/OpenAI 预设：提供有效 key 写 GAH_HOME/config.json（DeepSeek 已实测通）
- **架构核对（2026-12-02 18:2x，蓝图逐条比对）——A 级五项已全修复（2026-12-02 18:4x，0cde46a+f0ff89e，用户令「修复」）**：①chat 分集/归档——idle 30min（config.chatIdleMinutes 可配）超时分集，归档不经压缩移 chat/archive/，boot/30s 节拍/每次对话前三重巡检（session/episodes.ts 纯函数）；②单轮超窗 spill 兜底——400+溢出文案判定→>16K 字符工具结果落盘 spill/ 原位替换指引→同轮回退重试（loop spillDir 选项+spill 事件，compaction/spill.ts）；⑤AGENTS.md 管家版预置仅缺才建（prompt/agents-seed.ts：D5 六域/D4 双禁令/D1 记忆纪律/outbox+schedule_wake 约定，真机落盘实证，用户改写为准）；③mcp_server 孤儿当场修（taskkill /T 杀树）；vitest 73 绿。**遗留仅 ④session 端点组**（会话考据 API，三视图够日常，按需再落）。B 级已声明偏差：对话插队 steer（v1 互斥排队）、ripgrep/jobs 后置、quirks 逐商未开、GahProvision 未单列（模板纪律未破）、wake.jsonl 无截断。C 级当场修两处（孤儿杀树+手动卡失焦即收 0cde46a）
- **DSH 直接退役清尾（用户裁决「直接退」，免观察定案）**：`scripts/install_dsh.py`/`pack_dsh_runtime.py` 已删（git 历史可考）、`Paths::dshHome` 出口摘除、磁盘 `tools/dsh`+`tools/node` 摘除、托管家 dsh 数据目录打包墓碑 `%LOCALAPPDATA%/GoodyBox/dsh-retired-20261202.zip` 后删除（1.8MB，含 sessions/storages，可随时手删或解包考据）；其余已知边界：审批 seam 只挡未知工具名（内容级越界靠围栏+提示词禁令，OS ACL 后置）、发件日计数进程内存不持久、grep 为纯 TS 实现（ripgrep 后置可选）
- **红线提醒**：`--quit` 是体面退出（托盘同链），taskkill 强杀 GoodyBox.exe 仍是 P-080 红线；perf_baseline 已改走 --quit
