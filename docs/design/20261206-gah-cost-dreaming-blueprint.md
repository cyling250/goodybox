# GAH 降成本 + 做梦架构蓝图（T-127）

> 状态：**蓝图 v1（2026-12-06），待用户确认；确认后由下游实施，按批独立验收**。本会话只出蓝图与需求单，不落代码。
> 作者：架构 Agent_20261206014000 ｜ 需求单：[requirements/20261206-gah-cost-dreaming.md](../../requirements/20261206-gah-cost-dreaming.md)
> 前序：[20261202-agent-harness-blueprint.md](20261202-agent-harness-blueprint.md) §2.5（上下文五层装配 + 压缩 v1）。本蓝图修订其中三条——「定时任务走主时间线」「压缩触发判据」「时钟注入位置」，其余不变。
> 思想来源：Anthropic《The components of agent memory》（2026-11-06）——"做梦" = 离线记忆整备：回放转录、校对记忆、建索引、控注入层体积。Letta/UC Berkeley 的 sleep-time compute 同源。

## 0. 接手须知（下游先读这一节）

- **基线**：master `0cd4174`，工作区干净；tsc 干净；vitest **174 用例**；ctest **122**（build-check 旁路口径）。
- **存量偶发红**：`gah/test/wake-chain.test.ts`（真侧车集成测试）并行跑时偶发 `expected 'running' to be 'failed'`，单跑通过——runs 行转 failed 后立刻断言 task 状态、没轮询（批 1 第 1-6 条顺手修）。不是你的改动造成的。
- **生产**：T-126 的 C++ 改动尚未重链进生产 exe。批 2 重链时会一并编入——正常现象，T-126 的待验收项届时一并过。
- **模型**：config.json `provider.model = deepseek-v4-flash`（官方旧名，实际路由到 DeepSeek-V4.1-Flash-1017，按 Flash 计费）；思考强度 off。本蓝图不动 provider 预设。
- **余额**：2026-12-05 22:00 起 HTTP 402（Insufficient Balance），定时任务全部失败中。
- **红线**：① 不 cat / 打印 config.json（含 API Key；要读配置就写脚本脱敏）② 生产在跑时 C++ 验证只走 build-check，不碰 `build/`、不强杀进程；重链须用户托盘退出后**串行**（见 handover 常用命令）③ 每批独立验收，不通过即回滚，不带病进下一批 ④ 提示词里凡涉日期/时刻一律给字面值，不让模型推理（P-108/P-109）⑤ 提交与推送听用户指令。
- **取证脚本**：`temp_scripts/script_20261206_cost_analysis.py`（只读，可重跑对账）。

## 1. 问题：钱花在哪（2026-12-05 实测）

平台账单：**16,903,128 token / ¥6.19 / 535 次请求**（周六，全天闲时价）。

| 去向 | token | 占比 | 证据 |
|---|---|---|---|
| ① 重复执行（bug） | 3.16M | 19% | 45 个定时条目跑了 85 次 run；22 条被跑 2~4 遍 |
| ② 历史滚雪球 | 5.37M | 32% | 定时 run 均摊 10 万 token；单条工具结果最大 11.5 万字符进历史 |
| ③ 压缩 | 估 3.4~5.2M | 20~31% | 52 次/天；本地零记账 |
| ④ 输出 | 估 ~0.5M | token 少，**占费用 25~40%** | 16.8KB 日报全文重写 15 次；压缩落盘轮重写记忆文件 |
| ⑤ 其余未记账 | ~3M | — | 重试、失败轮、对话用量本地均无记录 |

### 五个根因

**R1 排空循环重入，同一条目被重复执行。** `gah/src/main.ts` 的 `processQueue` 有三个入口（`onEnqueued`、30s 拍、冷恢复），可并发；`session/inbox.ts` 的 `takeNextPending()` 取件时不改状态，条目要等 `runWakeItem` 真正开跑才转 `running`。窗口期内另一个循环再来取，拿到的还是它。时序实测：每小时第一个任务跑 1 次，第二个任务紧跟着跑 2~4 次。`inbox.ts` 注释里的「月报 4 连跑」就是这个病——当年加的 dedupKey 只挡住了重复入箱。

**R2 定时任务背着整条工作历史。** 每次 wake 都 `loop.run(session.messages(), …)`，归纳与待办两个任务共享一条只增不减的时间线；`goodybox_activity_daily` 的大结果（全天五流原文）无闸门直接进史，之后每小时、每轮都重发一遍。

**R3 压缩既是急件又是漏勺。** 触发线用「整轮累计 promptTokens」而非末轮真实用量（`compaction.ts` `shouldCompact`），2~3 轮的 run 在三分之一线就触发；保留地板 4 条消息把大结果留在基线里（实测压缩后/压缩前体积比最高 0.95）；落盘轮最多 4 轮且不带 system 前缀，缓存全未命中；全程不记账。它还把 MEMORY.md 灌成了状态快照档（71 行 9960 字符，占每次请求固定开销的 45%）。

**R4 时钟放在 system 提示第二段。** `prompt.ts` `buildSystemPrompt` 把「当前时间 HH:mm」接在人格段后面，system 是请求前缀的起点，分钟一变整段前缀作废，跨 run、跨对话轮的公共前缀只剩人格段。

**R5 活动数据只读得到当天开头。** `McpTools.cpp` `runActivityDaily` 只返回每流**前** 200 行、单行 2000 字符；过了 200 行之后的新活动永远读不到。管家被迫发明「哨兵时间戳」自查新增——MEMORY.md 里大量哨兵笔记即此产物；12-05 的 timeline 流 19:00 之后就读不到了，只能靠别的流硬凑。

## 2. 设计依据：价格与缓存规则（官方文档 2026-12-06 核对）

deepseek-flash，元/百万 token：

| | 闲时 | 高峰 |
|---|---|---|
| 输入·缓存命中 | 0.02 | 0.04 |
| 输入·缓存未命中 | 1 | 2 |
| 输出 | 4 | 8 |

高峰 = 北京时间周一至周五 9:00–12:00、14:00–18:00；其余（含周末）闲时。

缓存三条规则（DeepSeek《上下文硬盘缓存》）：

1. **整单元匹配**：命中的前提是完整匹配一个已落盘的「缓存前缀单元」，不再是旧的 64-token 粒度前缀。
2. 单元来源三种：每次请求的**用户输入结束位置**与**模型输出结束位置**各落一个；系统检测到多次请求的**公共前缀**会单独落盘（第三次起可命中）；长输入按固定间隔落盘。
3. 尽力而为，不保证命中；缓存几小时到几天后清空。

对本设计的含义：

- **run 内多轮**：第 k+1 轮完整匹配第 k 轮的输出结束单元，稳定命中。
- **跨 run**：稳定前缀（工具 schema + system + 任务正文）靠公共前缀检测，第三次起命中，尽力而为。
- 所以省钱的主力是**不背历史**，不是缓存；缓存是顺带收益。批 3 的命中率面板用来验证——命中率低再议。
- system 提示必须字节级稳定：时钟挪到 user 消息尾部（批 1 第 1-4 条）。

## 3. 目标架构

```
在线（醒着）                                  离线（做梦，03:30）
──────────────────────────────────────       ──────────────────────────────────
定时任务 ──► 无历史 run ──► autolog/           主时间线 session.jsonl ─┐
  (归纳+待办 每 2h / 月报 每晚 / 自定义 CRON)     对话 chat.jsonl + 归档 ─┼─► 切块 ─► 计划(只读)
                                                       │                │            │ 证据逐条校验
手动派活 / 回注 / 任务 ──► 主时间线 run ──► session.jsonl                │            ▼
                                                       │                └────► 执行(只写 memory/)
所有工具结果 ──► >8K 字符闸门 ──► 落盘+引用             │                          │
                                                       │                    快照可回滚 + 梦醒报告
压缩 = 兜底（末轮真实用量越线才触发）                   │                          ▼
每一次模型调用 ──► usage_log ──► 日预算熔断             └──────────► MEMORY.md 纯索引（≤200 行）
```

六条原则：

1. **状态在域数据与记忆里，不在转录里**——定时任务无历史运行。
2. **大结果不进上下文**——超过阈值落盘，回引用。
3. **压缩是兜底不是常态**——按末轮真实用量触发。
4. **前缀稳定**——时钟进 user 尾部；定时任务不写 memory/。
5. **每次调用都记账**——日预算熔断，超了就停定时任务。
6. **离线整备记忆**——两段式做梦 + 证据校验 + 快照回滚。

预期成本（估算，闲时价，误差 ±50%，以批 3 面板与平台账单为准）：

| 阶段 | 日成本 | 说明 |
|---|---|---|
| 现状（12-05） | ¥6.19 | 每小时×2，含重复执行与压缩 |
| 批 1 后 | ¥1.4~2.2 | 仍是每小时×2；输出（日报全文重写）成为大头 |
| 批 1+2 后 | ¥0.5~0.7 | 每 2 小时×1 + 月报 |
| 批 1~4 后 | ¥0.55~0.75 | 加做梦 ¥0.05~0.2/晚 |
| 再加批 5a | ¥0.35~0.45 | 日报改追加写，输出骤降 |

## 4. 分批实施

### 批 0（用户，零代码，可选）

网页「自动化任务」页把三个 CRON 改成 `0 */2 * * *` / `0 */2 * * *` / `0 21 * * *`，立减约 60%。批 1 当天能落地就跳过。**充值建议等批 1 落地之后。**

### 批 1：TS 止血五修（侧车重启即生效，不动 exe）

**目标**：消掉 R1~R4。期望降幅最大的一批。

| # | 改动点 | 做什么 |
|---|---|---|
| 1-1 | `session/inbox.ts` `takeNextPending` | 改为**取即认领**：同步置 `status:"running"`、`startedAtMs`、落快照后再返回。更新注释写明 P-119 机理 |
| 1-1 | `main.ts` `processQueue` | 加单飞闸：`if (draining) return; draining = true; try {…} finally { draining = false }`。`runWakeItem` 里对 inbox 的 running 置位删掉（认领已置），`runDb` 的 running 行保留 |
| 1-2 | `session/inbox.ts` | `WakeItem` 加 `stateless?: boolean`；`enqueue` 加第 5 参；导出纯函数 `isStateless(item)`：字段有值取字段；否则 `source==="schedule" && !deliverAtMs` |
| 1-2 | `tools/agent.ts` `createScheduleWakeTool` | 加可选参 `{ stateless?: () => boolean }`，排定时带上——后续唤醒继承排定它的那次 run 的模式 |
| 1-2 | `session/store.ts` | 新增 `AppendLog`（按日分文件 `<dir>/<YYYY-MM-DD>.jsonl`，同步追加，构造时清 30 天前文件）；`main.ts` 建实例指向 `home/autolog/` |
| 1-2 | `main.ts` `runWakeItem` | `const stateless = isStateless(item)`；base 取 `[]` 或 `session.messages()`；消息与 meta 按模式写 autolog 或 session；压缩判定加 `!stateless &&`；`runCtx.stateless` 在 run 开头置位、finally 复位（`runCtx` 须声明在工具装配之前） |
| 1-3 | `prompt/prompt.ts` | `buildSystemPrompt` 去掉 `currentTimeLine` 那一段；`PromptContext.now` 删除；新增 `withClock(text, now)`（正文后接空行 + `currentTimeLine`） |
| 1-3 | `main.ts` `runWakeItem` / `runChat` | 两处 `loop.run` 的用户文本改 `withClock(…)` |
| 1-4 | `compaction/spill.ts` | 新增 `PROACTIVE_GATE_CHARS = 8192` 与 `gateToolResult(content, spillDir, tag, threshold?)`：不超阈值原样返回；超了写 `spill/gate-<tag>.md`，回「已落盘 + 前 1500 字符 + 取用指引」；**落盘失败则硬截断到阈值**（不许原样放行）。既有的溢出兜底 `spillLargeToolResults` 不动 |
| 1-4 | `loop/loop.ts` | `LoopOptions.toolResultCapChars`（默认 8192，0 关）；工具结果回填前过闸；发 `spill` 事件 `{proactive:true}`；`tool-result` 事件带闸后内容 |
| 1-4 | `tools/fs.ts` `read_file` | 加可选 `start_line`（1 起）与 `max_lines`，行 first_line 前缀「第 a–b 行 / 共 N 行」；描述里写明分段读取 |
| 1-5 | `loop/loop.ts` | `RunOutcome` 加 `lastPromptTokens`（末轮真实 promptTokens） |
| 1-5 | `main.ts` | `shouldCompact(outcome.lastPromptTokens)` |
| 1-5 | `compaction/compaction.ts` | `SAVE_TURNS_MAX` 4→1；`compact` 加 `opts?: { systemPrompt?, onUsage? }`——落盘轮对话以**本次 run 用过的那份 system 提示**开头（吃缓存）；`MSG_SERIALIZE_CAP` 4000→1200；新增总量上限 `SERIALIZE_TOTAL_CAP = 60_000` 字符，超了省略最早的并标注；`shouldCompact` 注释改正 |
| 1-6 | `test/wake-chain.test.ts` | task 状态改为轮询到 failed（同 45s deadline），修存量抖动 |

闸门 stub 文案：

```
[工具结果过大（N 字符），全文已落盘 spill/<rel>。MCP 工具请缩小查询范围（时间窗/流/行数）；
文件可用 fs read_file 的 start_line/max_lines 分段读取 spill/<rel>。开头：<前 1500 字符>…]
```

**测试（vitest，新增/调整）**：

- `drainer.test.ts`（新）：把排空循环抽成 `session/drainer.ts` 的 `createDrainer(inbox, runOne)`，main 改用它。假 `runOne` 挂起期间并发调三次 drain，断言每条目只执行一次。
- `session.test.ts`：`isStateless` 四格矩阵（schedule 无延迟 / schedule 有延迟 / 显式 true / manual）；`enqueue` 带 stateless；取即认领。
- `loop.test.ts`：>8K 结果模型侧只见 stub、spill 文件存在、事件 proactive；落盘失败降级截断；`lastPromptTokens` 取末轮。
- `fs.test.ts`：行区间读。
- prompt 相关用例：system 提示不含「当前时间」；`withClock` 拼接。
- `compaction.test.ts`：落盘最多 1 轮；system 提示在首；序列化上限；`onUsage` 回调。
- `wake-chain.test.ts`：schedule 源 wake 的消息不进 `session.jsonl`、进 autolog；同条目只跑一次。

**验收**：tsc 干净 / vitest 全绿（174 + 新增）；真机——侧车重启后等两个整点：`session.jsonl` 不再因定时任务增长；`autolog/<日期>.jsonl` 有记录；无新的 `session-compacted` 行；每个 wake 条目恰有一条 run-finished；DeepSeek 控制台每小时请求数 ≈ 任务数 × 轮数（此前 12+）。

**回滚**：revert 本批提交 + 重启侧车。

### 批 2：C++ 两件套 + 活动数据时间窗（一次重链）

**目标**：落实用户批注——「两件套，每两个小时调用一次，归纳日志整理待办。每天晚上执行月报」；修 R5。

| # | 改动点 | 做什么 |
|---|---|---|
| 2-1 | `core/agentharness/AgentHarness.h/.cpp` | `ScheduleCrons` 改两键：`digest = "0 */2 * * *"`、`monthly = "0 21 * * *"`；`ScheduledTaskDue` 去 `todo`；`dueScheduledTasks(nowMs, lastFired, crons)` 去掉 `todoEnabled` 参 |
| 2-2 | `AgentHarness.h/.cpp` | 三条 prompt 常量从 `AgentInboxModule.cpp` 迁入（模板唯一归属随之迁到 agentharness，与调度判定同库可单测）；新增纯函数 `enum class BuiltinTask { Digest, Monthly }` 与 `QString builtinTaskText(BuiltinTask, bool todoEnabled, qint64 nowMs, const QHash<QString,qint64> &lastFired)` |
| 2-3 | `app/modules/AgentInboxModule.cpp` `scheduleTick` | 删三个常量与 `fire("todo")`；overrides 读取去掉 `todoCron` / `todoIntervalHours`；`fire` 改调 `builtinTaskText`，**读 `bookmarks["digest"]` 须在 `insert` 之前** |
| 2-4 | `mcpserver/McpTools.cpp` `runActivityDaily` 与描述符 | 见下「activity_daily 规格」 |
| 2-5 | `gah/src/admin/overrides.ts` | `BUILTIN_DEFAULTS` 改两键；`legacyCron` 去 `todoIntervalHours` |
| 2-6 | `gah/web/index.html` `#view-sched` | 内置区三个 CRON 输入改两个（删 `ivTodo`），标签与 placeholder 同步；保存 payload 去 `todoCron` |
| 2-7 | `ui/settings/SettingsDialog.cpp` 「待办自动管理」卡 | 标题与说明改为「归纳时顺带整理待办」，开关键不变 |
| 2-8 | `gah/src/obs/obs.ts` `scheduleKind` | 代码不动；补契约测试（见下） |

**任务头（C++ 生成，全部字面值）**：

```
今天是 2026-12-06（当地时间，下同），不是任何其他日期。当前时刻 21:00。
上次归纳时刻：2026-12-06 19:00（本次只归纳此后的活动）。        ← 仅归纳任务有这一行
```

「上次归纳时刻」规则：取 `bookmarks["digest"]`；不存在、或不是今天 → `今天 00:00`。读旧值必须在写新 bookmark 之前。

**归纳任务正文**（`定时归纳` 为 TS `scheduleKind` 的识别词；全文**不得出现**「待办自动管理」「月报探查」）：

```
这是 GoodyBox 预置的定时归纳任务（每两小时一次），供桌面日历展示今日摘要。请：
1) 调 goodybox_activity_daily 取活动增量——since 参数传上文「上次归纳时刻」；
2) 调 goodybox_digest_read_daily 读今天已有的日报（如有，date 传上文给出的今天日期）；
3) 合并归纳后调 goodybox_digest_write_daily 写回今天日期的日报——每次都是对本日记录的增量
更新（保留原有条目，把最新的键入与活动补充进去）。
规则：日报每天只有一个文件——已存在则更新原文件（保留原有条目、增量修订），不存在才新建；
禁止改名或另存副本。本时段没有新活动数据时不要改写文件。
```

开关开时追加（原 `kTodoPrompt` 第 2 步起全文保留，仅首句改「结合上面已取的活动数据与今日日报」；提案制规则四条、标题 ≤10 汉字规则**逐字保留**）：

```
另外请顺手整理待办：
1) 结合上面已取的活动数据与今日日报，调 goodybox_todo_list 看今天起未来 7 天的已有待办；
2) ……（原文）
```

收尾行（始终有，按开关裁剪括号内容）：

```
收尾：用一段话总结——本次日报补充了什么时段、（提交了哪些待办提案及 reason 要点、）核对后无需
变更的事项；不要提问。本任务不写 memory/ 文件（记忆由夜间整备统一维护）。
```

无历史运行后「哪些提案仍在等待裁决」无从得知，原待办提示里这句删掉。

**月报任务正文**：原文保留，「每天一次」改「每天晚上一次」。

**activity_daily 规格**（`runActivityDaily`）：

- 新增可选参 `since`：`YYYY-MM-DD HH:mm`。给了就只保留该时刻之后的记录，取其中**最近的** `max_lines` 条（尾部语义）；格式非法回 err。
- 行时间取 `ts`，没有取 `end`，再没有取 `start`；给了 `since` 而行里无时间 → 跳过。
- 上限收紧：单行 2000→400 字符；`max_lines` 默认 200→60、上限 500→200；新增总量预算 20,000 字符，超了停并标 `truncated`。
- `stream=all` 的流顺序：timeline、textlog、ocrtext、clipboard、keys（最不值钱的最后）。
- 每流回包加 `count`、`first_ts`、`last_ts`。
- 描述符补一句：「写日报请传 since 只取增量」。

**契约测试**：

- C++（`tests/domain_tests.cpp`）：`agentHarnessScheduleDue` 改两件套口径；新增 `agentHarnessBuiltinTaskText`——开关开/关时附加段有无、收尾行裁剪、任务头三个字面值、`上次归纳时刻` 的今日/跨日两分支、识别词包含与禁词不包含；`mcp_activity_daily_streams_and_whitelist` 扩或新增 `mcp_activity_daily_since_tail_budget`（since 过滤、尾部、行截断、预算、非法 since、无时间戳行）。
- TS：`obs.test.ts` 加归纳任务新措辞 → `记录归纳`；`gateway.test.ts`、overrides 相关用例同步两键。

**验收**：0 代码警告 / ctest 122+新增 无跳过 / vitest 全绿；用户托盘退出→串行重链→拉起；真机——下个偶数整点 `wake.jsonl` 只入箱一条 schedule；autolog 里该 run 的 `activity_daily` 调用带 `since`、结果未被闸门截断；日报新增时段正确；待办提案弹窗行为不变。

**回滚**：revert 后按旧提交重链。

### 批 3：TS 全量记账 + 预算熔断 + 网页面板

**目标**：回答「花在哪」，并保证不再出现无感超支。依赖批 1。

| # | 改动点 | 做什么 |
|---|---|---|
| 3-1 | `provider/provider.ts`、`provider/types.ts` | `SseChunk.usage` 加可选 `prompt_cache_hit_tokens` / `prompt_cache_miss_tokens`；`Usage` 加可选 `cacheHitTokens` / `cacheMissTokens`，缺失按 0；loop 累加 |
| 3-2 | 新增 `usage/cost.ts` | 纯函数：默认价表（闲时 元/百万：未命中 1、命中 0.02、输出 4；高峰 ×2）、`isPeak(tsMs)`、`estimateCostCny(usage, tsMs, prices)` |
| 3-3 | `db/db.ts` | 新表 `usage_log(seq, tsMs, runId, kind, model, promptTokens, completionTokens, cacheHitTokens)`；`appendUsage`；`usageDaily(fromMs, toMs)` 按本地日与 kind 聚合；`selectReadOnly` 白名单加 `usage_log` |
| 3-4 | `config/config.ts` | `pricing?`（三单价 + 倍率，缺省同 3-2）、`budget?.dailyCny`（缺省 2，0 关） |
| 3-5 | `main.ts` | 统一入口 `recordUsage(kind, runId, usage, tsMs)`，五个调用点全覆盖：wake（`run` / `run-auto`）、chat（`chat`）、压缩两轮（`compact-save` / `compact-summary`，经批 1 的 `onUsage`）、测试连接（`test`） |
| 3-6 | 新增 `usage/budget.ts` | `createBudgetGuard(…)`：两道闸——①今日估算 ≥ 日预算 ②provider 报 401/402/403 后上锁。只拦**无历史的定时类** run（置 failed、error 写明原因），不拦对话与手动派活；每道闸每天至多发一条托盘通知；任一次模型调用成功即解锁 |
| 3-7 | `outbox/reply.ts` | 新增 `writeOutboxNotice(home, kind, runId, body)` → `通知-<kind>-<runId8>.md`（文件名即气泡标题，沿用失败件口径）。实现前核对 `AgentOutboxModule` 对文件名前缀无白名单 |
| 3-8 | `gateway/server.ts` | `GET /usage/daily?days=7`：逐日 token 三分 + 估算金额 + 请求数 + 按 kind 占比；`today`、`budget{dailyCny, usedCny}`、`pricing` |
| 3-9 | `web/index.html` `#view-agent` | 新卡「用量与费用」：今日估算金额、预算进度条、token 三分、近 7 天迷你柱状、按类别占比、一句口径说明（官方价估算，高峰 ×2，以平台账单为准） |

**kind 取值**：`run`、`run-auto`、`chat`、`compact-save`、`compact-summary`、`dream-plan`、`dream-apply`、`test`。

**测试**：`cost.test.ts`（闲时/高峰/混合、字段缺失）；`db.test.ts`（写入、按日聚合、白名单）；`provider.test.ts`（缓存字段解析与缺失容错）；`budget.test.ts`（两道闸、每日一条通知、解锁）；`gateway.test.ts`（`/usage/daily`）。

**验收**：vitest 全绿；真机跑一天后，面板与 DeepSeek 控制台当日金额相差在 ±20% 内；缓存命中率可见。

### 批 4：做梦 v1（TS）

**目标**：落地离线记忆整备。依赖批 1（主时间线不再被定时任务污染）与批 3（用量分类）。

新增 `gah/src/dream/`：`state.ts`、`collect.ts`、`prompts.ts`、`dream.ts`；测试 `gah/test/dream.test.ts`。

**输入**（`collect.ts`，纯函数优先）：主时间线 `session.jsonl` + 对话 `chat.jsonl` 与 `chat/archive/*.jsonl`。只取 message 行与 `run-failed` meta；**不取** `session-compacted` 检查点（摘要不是证据）与 autolog（定时任务转录是流水，无记忆价值）。游标 `dream/state.json` 的 `cursorTsMs`，回看 10 分钟重叠。渲染每行：时间 + 角色 + 截断正文（用户 600 / 管家 800 / 工具入参 300 / 工具结果 200 字符）。按行累积到 2 万字符切块，不跨行切。

**两段式**：

1. **计划**（只读）：独立 `AgentLoop` 实例，工具仅 `fs`（只读模式）与 `grep`，最多 4 轮。产出 JSON 计划。
2. **证据校验**（代码，确定性）：`corrected` / `added` / `unresolved` 每条的 `evidence` 须**逐字**出现在本块转录里——空白归一后取前 60 字符做子串匹配，证据短于 12 字符不算。对不上的条目丢弃并计数。
3. **执行**（只写）：独立 `AgentLoop`，工具 `fs`（写范围限 `memory/`）与 `grep`，最多 10 轮。只喂已校验的条目。计划为空则跳过。

**安全**：

- 执行前把 `memory/` 整体拷到 `dream/snapshots/<时刻>/`，留最近 7 份；回滚 = 拷回。
- `tools/fs.ts` `createFsTool` 加 `opts?: { writeRoots?: string[]; readOnly?: boolean }`：写动作限在 writeRoots 内，readOnly 时写动作直接回错误；读范围不变。
- 归档 = 剪切式移入 `memory/archive/`，不删历史（沿用 AGENTS.md 记忆纪律）。
- MEMORY.md 保持索引：执行后超 200 行则在报告里标红，不自动改。

**调度**：`config.dream { enabled: true, cron: "30 3 * * *", maxChunks: 4 }`。30s 拍里判 `cronMatches` 且今天没跑过且有积压 → 经 `serial` 链执行；**开跑即写 `lastRunAtMs`** 防重复触发，分钟桶去重口径同 `dispatchUserTasks`。机器夜里没开机就顺延，游标保证不丢。走批 3 的预算闸。

**报告**：`dream/reports/<时刻>.json` + `.md`（处理块数、纠正/新增/归档/悬而未决、被证据校验丢弃数、实际改动文件、用量）。`corrected` 或 `unresolved` 非空才发托盘通知，否则静默。runs 表落 `source:"dream"` 两行（计划/执行）。

**端点与网页**：`POST /dream/run`（手动触发）、`GET /dream/status`（上次做梦、积压块数、最近报告）、`GET /dream/report?file=`（文件名过 `safeName`）。`#view-context` 新卡「记忆整备（做梦）」：状态行 + 「立即做梦」按钮 + 最近报告摘要。

**计划提示词**（`prompts.ts` `PLAN_PROMPT`，正文前接系统提示）：

```
【做梦 · 记忆整备——计划阶段（只读）】
现在是离线时段，你在整理自己的记忆。下面是一段你此前工作的原始转录（可能包含多次唤醒或对话）。
请对照转录检查并改进记忆，产出一个「修改计划」。本阶段只读：不要写任何文件。

记忆是对「未来还会用到什么」的预测。值得长期保留：用户的偏好与长期约束；用户做过的重要决定；
验证过的做事规则（附上你是怎么知道它成立的）；犯过的错及其纠正；尚未了结的事项。
不值得保留：随时能从工具或域数据重新读到的状态；过程性细节；一次性流水。

逐项检查：
1) 校对——转录证据与现有记忆冲突：记忆写错了、已经过时、或当初只是口头宣称而转录里并没有
   相应的工具调用或落盘证据。记入 corrected。
2) 提炼——转录里值得长期保留、而记忆里还没有的内容。记入 added。
3) 归档——只该留在主题文件里的细节、已过期或纯过程的条目。记入 archived（移入 memory/archive/）。
   MEMORY.md 应保持为索引：一行一条指向主题文件，不放状态快照。
4) 悬而未决——你自己判断不了、需要用户拍板的事。记入 unresolved。

证据规则（硬约束）：corrected / added / unresolved 的每一条都必须带 evidence——从下方转录里
【逐字】摘录的一句原文，不改写、不概括。摘不出原文的条目不要写进计划：代码会逐条核对摘录是否
真的出现在转录里，对不上的条目会被丢弃。宁可少记，不可错记。

只输出一个 JSON 代码块，不要其他文字：
{ "corrected": [{"note":"memory/文件.md","before":"原记述","after":"改正后","evidence":"逐字原文"}],
  "added":     [{"note":"memory/文件.md","summary":"要记什么","evidence":"逐字原文"}],
  "archived":  [{"note":"memory/文件.md","reason":"为何归档"}],
  "unresolved":[{"question":"要问用户什么","evidence":"逐字原文"}] }
没有内容的数组写 []。现有记忆索引（MEMORY.md）已在系统提示里；主题文件用 fs 工具按需读取。
```

后接「转录时段」与转录正文。`APPLY_PROMPT` 骨架：

```
【做梦 · 记忆整备——执行阶段】
按下面的「已校验计划」修改记忆文件。只能写 memory/ 目录；不删除任何内容，归档一律剪切式移入
memory/archive/。
- corrected：把 note 文件里的 before 改为 after；
- added：写进 note 文件（已有对应小节就并入，不重复建文件），需要时在 MEMORY.md 加一行索引；
- archived：移入 memory/archive/ 并更新 MEMORY.md 索引。
约束：MEMORY.md 保持为索引，不超过 200 行；每行一条，细节放主题文件。
完成后只回复一个 JSON 代码块：{"applied":["做了什么"],"skipped":[{"note":"…","why":"…"}]}
```

**测试**：游标过滤与重叠、渲染截断、切块边界、空输入；证据校验正反例（逐字通过、改写不通过、空证据不通过）；JSON 提取（围栏块、裸 JSON、垃圾输出 → 不执行）；`fs` 写范围与只读；state 读写与推进；快照与保留 7 份；每日一次与分钟桶去重。

**上线步骤**：① 网页「立即做梦」跑一次，用户看报告与 memory 改动 ② 连续 3 晚看报告 ③ 无误后保持夜间 CRON。现存的哨兵、压缩点快照类笔记由首次做梦按「可随时重读的状态」规则归档，不手工清。

**回滚**：`dream.enabled=false`；需要时从 `dream/snapshots/<时刻>/` 拷回 `memory/`。

### 批 5：可选项（批 1~4 验收后按面板数据决定）

| # | 项 | 价值 | 改动 |
|---|---|---|---|
| 5a | 日报/月报追加写 | 输出从每 run 4~6K 降到 ≤1K token；「原有条目一字不动」从提示词约束变成结构保证 | `goodybox_digest_write_daily` 与 `_write_monthly` 加 `append` 布尔参（不改工具件数）；提示词改「只写新增小节，小节标题带时段」 |
| 5b | 月初补上月 | 现行逻辑「只记本日之前」使每月最后一天永远进不了当月月报 | 月报正文加一句：今天是 1 号时先对上月做同样检查 |
| 5c | 主时间线空闲归档 | 做梦稳定后，压缩可进一步退场 | 复用对话分集机制，空闲 N 小时且已消化则归档重开 |
| 5d | 定时任务工具面裁剪 | 固定开销再降约三分之一（命中价下收益有限） | `loop.run` 加每 run 工具覆盖；内置归纳任务只暴露 digest/todo/activity + fs/grep |
| 5e | 失败补跑 | 归纳 run 因 5xx/断网失败时该时段留洞 | 无历史定时 run 可重试类失败 → 30 分钟后重排同文本，至多 2 次 |
| 5f | API Key 解析序对调 | 网页改的 key 在侧车重启后不再被 INI 旧值覆盖（P-122，按代码推演未实测） | `main.ts` 解析序改 config.json 优先、环境变量兜底，与 T-120「config.json 唯一真源」对齐；补单测 |

## 5. 决策记录

### AI 代决假设（可见、可推翻）

1. 「两件套」= 两件任务：归纳与待办**合并为一次 run**（每 2 小时），月报每晚一次；不是归纳、待办各跑一次。
2. 月报默认 21:00，做梦默认 03:30。
3. 归纳任务里的待办整理受现有「待办自动管理」开关控制。
4. 自定义 CRON 任务同样无历史运行。
5. 定时任务不写 `memory/`。
6. 日预算默认 ¥2，只拦定时类 run。
7. 做梦 v1 不消化定时任务转录；先手动验收再开夜间自动。
8. 批 5 暂不做。
9. 归纳 run 夜间照常跑（无活动时只付固定开销）；想省可在网页把 CRON 改成 `0 9-23/2 * * *`。

### 明确不做

- 不动 provider 预设、审批闸、C++↔GAH 的 wake 协议、inbox 状态机。
- 不为缓存命中率引入「先调工具取时间」的额外一轮——稳定前缀靠公共前缀检测，成本低，先观察。
- 不把压缩改成纯代码截断——LLM 摘要在主时间线上仍是合适的兜底。

## 6. 风险

| 风险 | 对策 |
|---|---|
| 合并后模型顾此失彼，漏做待办整理 | 收尾行强制分别交代；验收时看提案数是否与合并前同量级；不行就拆回两个任务错峰各跑 |
| 公共前缀检测不命中，固定开销按未命中计 | 单 run 上限多花约 ¥0.01；批 3 面板看命中率，低再议 |
| 无历史 run 丢了跨次连续性 | 连续性本就该在域数据与 memory；schedule_wake 已做继承；验收期留意「忘了上次做了什么」类回复 |
| 做梦把幻觉写进记忆 | 两段式 + 逐条证据校验 + 快照回滚 + 首月只发报告不自动改的选项（把 `dream.apply=false` 留作开关位） |
| 归纳失败留洞（现状即有） | 批 5e |
| MEMORY.md 变化打断公共前缀 | 定时任务不写 memory；记忆改动集中在夜间 |
