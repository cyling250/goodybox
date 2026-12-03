# 需求单：工作流时间线全量可见 + 收件箱运行时面板（T-114，v0.6.2 批次）

> 2026-12-03 · Agent_20261203163000
> 依据：用户批注「看不到对话过程，要像 DSH 一样看到模型在思考什么、调用什么；收件箱页要展示 skills/MCP/个性化提示词/上下文——Always-on 不等于隐藏」

## 一句话目标

收件箱条目的工作流时间线改为 gah.db 全量读取（重启不丢），并把每轮模型输出渲染成对话过程；同页新增「运行时」面板：上下文用量 / 工具清单（内置+MCP）/ 技能清单 / AGENTS.md 个性化提示词。

## 交付物

1. **时间线修复**：`/run-events` 从内存环（50 run×500 条，重启清零——现症根因）改为读 gah.db events 表（data JSON 还原，取最新 500 条）；压缩开始/完成、回信落 outbox 三类事件补抓进库；删除死代码内存环
2. **对话过程渲染**：web 时间线 `assistant-message`（loop 本就每轮发全量消息，含工具调用间的模型文本）映射为「模型输出」并按文本渲染（非 JSON 堆）；tool-call/tool-result 沿用
3. **运行时面板**：收件箱页新增可折叠面板（默认展开）——①上下文：窗口 tokens / 最近一轮输入·输出 tokens（时间）/ 会话消息条数 / 压缩次数；②工具：内置 N 件 + MCP N 件名单；③技能：N 个（name+描述）；④AGENTS.md 全文（32KB 上限与装配口径一致）
4. **网关**：新增 `GET /runtime`（鉴权同源）；main 提供 runtimeSnapshot
5. **测试**：gateway /runtime plumbing 用例；vitest 全绿

## 关键约束

- 不新增 npm 依赖；AGENTS.md 读取与 buildSystemPrompt 同一 32KB 截断口径
- usage 追踪 = 最近一轮（wake+chat 都更新）；压缩计数内存累加（重启归零可接受，面板标注「本次运行」）
- 时间线空态文案改为「早于记录上线的条目仅显示终态」（DB 化后不再有过期说辞）

## 验收标准

1. 重启侧车后，历史条目展开仍见完整工作流（含模型输出/工具调用/结果）
2. 运行时面板四块信息齐且数字正确（对照 config/AGENTS.md/工具数）
3. vitest 全绿；scratch 实例浏览器 E2E 过

## AI代决假设

- 模型的「思考」呈现 = 逐轮 assistant-message 全文 + 工具调用流（provider 无独立 reasoning 通道；DSH 同粒度）
- 面板放收件箱页（用户指明「这个页面」），details 默认展开可折叠
- 上下文窗口数取 config.provider.contextTokens；不展示历史逐轮 usage（只最近一轮）
- 技能根目录沿用 config.skillsRoot 缺省 home/skills；MCP 未接入时显示「未接入」
