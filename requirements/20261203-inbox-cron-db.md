# 需求单：收件箱增删查+自动化任务页+本地数据库（T-109 候选，v0.6.2 批次）

> 状态：**✅ 已完成（2026-12-03 三批落地+真机验收，见 handover T-109）** · 2026-12-03 · Agent_20261202122000
> 依据：用户三批注（多选删除/自动化任务页含 CRON/本地数据库类 SQL 查询）+ 动态页删除裁决（前轮）
> 上位蓝图：docs/design/20261202-agent-harness-blueprint.md（§2 收件箱=always-on 核心）

## 一句话目标

把 GAH 事件收件箱升级为 always-on 的第一操作面：完整增删查（多选批量删、谁都不许改）+ 每事件专属工作流视图；自动化任务独立成页（内置间隔可调 + 用户自定义 CRON）；runs/events 落本地 SQLite，提供按字段类 SQL 查询。

## 交付物

1. **web 三视图重构**：删动态页；收件箱=第一主视图（状态条+增/删/查+多选批量删+每条目工作流时间线）；新增「自动化任务」页（内置区+自定义区）
2. **GAH gateway 新端点**：POST /wake/delete（单删+批量）、GET /run-events?runId=（per-run 事件）、GET/POST /schedule（内置间隔读取/调整 + 自定义任务 CRUD）、GET /query（结构化过滤+只读 SELECT）
3. **本地数据库**：node:sqlite 落 `%LOCALAPPDATA%/GoodyBox/gah/gah.db`——runs 表（id/source/text/status/时刻/reply）+ events 表（run_id/ts/type/data）；全量持久化（不再 50-run 内存环）
4. **调度引擎升级**：内置三件套间隔可调（agentDataDir/builtin-overrides.json）；用户自定义任务（user-tasks.json：name/cron/prompt/enabled）+ CRON 五段解析器（零依赖）
5. **测试**：CRON 解析器/删除 tombstone/数据库读写与查询/调度到期判定 各组用例；vitest 全绿

## 关键约束

- **谁都不许改**：无任何编辑端点；删除=tombstone 追加（JSONL/DB 均保审计痕）；内置任务 prompt 内容锁定（UI 不提供改，常量区唯一归属）
- CRON=标准五段（分 时 日 月 周），零依赖手写解析（禁新 npm 运行时依赖）
- DB 查询只读：前端结构化过滤→参数化 SQL；高级模式仅允许 SELECT 白名单
- 动态页整页删除；feed 事件环保留为内部通道（收件箱页 SSE 实时刷新用）
- 构建 0 警 + vitest/domain_tests 全绿 + 真机验证（增删查/CRON 触发/DB 查询逐项）

## 验收标准

1. 收件箱：增（派活）→ 列表即时出现；多选勾选→批量删→tombstone 落档；点开任一条目→该事件完整工作流时间线
2. 自动化任务页：内置三项间隔改后下个周期按新间隔触发；自定义任务按 CRON 准点触发（测试+真机各一例）
3. DB：重启后 runs/events 完整可查；结构化过滤+SELECT 查询返回正确结果
4. 动态页不存在；导航三项：对话/收件箱/任务（自动化任务=第四项）

## AI 代决假设

- DB 引擎=node:sqlite（Node 24 内置零依赖，已验证可用）；不引 better-sqlite3
- 内置间隔可调的粒度：记录归纳=每 N 小时（N≥1）；月报探查=每日 HH 时；待办管理=每 N 小时——均为数字/时刻输入，不做 CRON（内置保持简单）
- 用户自定义任务上限 20 条（防滥用，可后调）
- 查询高级模式（裸 SELECT）仅开放 runs/events 两表只读白名单
- 动态页统计表不迁 UI（obs.ts 落盘保留考据）；「上次自动化结论」保留在状态条
- 手动派活入口=收件箱页输入框（原对话页聊天入口不动）

## 分期

- **第一批**：收件箱增删查+多选+tombstone+per-run 工作流（内存版）+删动态页
- **第二批**：node:sqlite 落库（runs/events 持久化+查询端点+结构化过滤/SELECT）
- **第三批**：自动化任务页（内置间隔+自定义 CRON+调度引擎升级）+ 全量测试+真机验收
