# GoodyBox 自研智能体蓝图（GAH：GoodyBox Agent Harness）

> 状态：**已批准动工 · M0+M1+M2 完成（2026-12-02，T-108：M2 三原语/三视图/收件表发件箱换接（84f0bc5·93e06f2·6cc7807·0307701），vitest 61 绿+domain_tests 120 绿，验收全链实证（收件表→排空→自排延迟唤醒→提醒→outbox）；M3 待批准动工；进度见 handover 当前任务块）** · 2026-12-02 16:0x · Agent_20261202122000
> 路线裁决（用户批注+三问三答）：**A 自研 harness**；甩掉 DSH 的插件/工作区/自动任务，保留其内核语义为参照；DSH 过渡期原样保留可回退，验收达标再切换。
> 交互模型（用户核心之问「Always-on Agent 该如何与用户对话」的答案）：**一个智能体、一条事件流、三个视图**——见 §2。
> 前序文档：[20261202-always-on-refactor-plan.md](20261202-always-on-refactor-plan.md)（整装 DSH 路线，被本蓝图取代，其 GoodyBox 侧骨架设计与验收 A1~A6 继续有效）；[requirements/20261202-personal-agent.md](../../requirements/20261202-personal-agent.md)（六决议 D1~D6 全部存活）。

## 1. 一句话定调

**GAH = 我们自己的 always-on harness（Node/TS 侧车）**：内核只做七件事（模型接入/agent 循环/工具管线/会话持久化/压缩/审批/网关），不做插件系统、不做工作区、不做定时任务；**GoodyBox = 唯一宿主与唤醒权威**（事件收件表+定时器+审批应答+通知），**goodybox_mcp_server 31 件域工具原样过桥**。

## 2. 交互模型：一个智能体、一条事件流、三个视图

原则：①智能体只有一个（一份记忆、一条连续工作生命，不存在"开会话找它"）；②事件流是主干，对话是有始有终的 episode，永不与自主工作混入同一时间线（DSH 会话垃圾的根因即此）；③任务的载体是持久对象+状态机，不是聊天记录。

| 视图 | 交互原语 | 内核映射 | 形态 |
|---|---|---|---|
| 对话 | 用户即时交流 | `chat.send` → 同步流式轮，episode 归档 | Ctrl+G 打开当前/最近一集 |
| 动态（Feed） | 自主处理产出 | `wake(events)` → 异步轮，产物入 feed；重要项上浮通知卡 | 可折叠时间线，每条=一次自主 run 摘要 |
| 任务 | 用户委派 | `task.create` → 持久对象+状态机（已受理→执行中→待确认→完成/失败），跨多轮推进，可挂起提问变卡片 | 任务列表+详情，产出挂任务下 |

打断语义：对话可 steer 插队自主轮；任务提问不阻塞其他工作（deferred）；任务建立入口=对话中说/任务视图建/快捷指令卡，三路同归收件表。记忆三层共用（MEMORY.md+主题文件+归档），transcript 按集/按轮分开。

总体架构图：[assets/gah-architecture.svg](assets/gah-architecture.svg)（含上下文分层与压缩触发双面板）。

### 2.5 上下文管理——单一智能体如何持有上下文（2026-12-02 用户之问的定稿答案）

**单一智能体 ≠ 单一无限窗口**：连续的是身份与记忆，窗口是按集装配的有限工作集。两类记忆分工与用户直觉一致——**文件记忆=持久记忆**（agent 每轮"翻着看"：索引自动注入=自动翻，主题文件 JIT=按需翻），**临时上下文=工作窗口**（可能命中 provider KV 缓存）。五层装配（自上而下，缓存友好排序）：

| 层 | 内容 | 寿命 | 缓存 |
|---|---|---|---|
| ① 稳定前缀 | persona＋AGENTS.md＋技能摘要 | 永久 | 慢变·跨会话命中 |
| ② 记忆索引 | MEMORY.md（每集开头刷新注入） | 持久 | 集内稳定 |
| ③ 主题记忆 | notes/tasks/*.md | 持久 | JIT 工具按需读，不常驻 |
| ④ 工作上下文 | 滚动工作会话·对话集 transcript | 会话级 | 连续追加·集内高命中 |
| ⑤ 压缩摘要 checkpoint | 老段浓缩 | 随会话 | 重建缓存一次 |

**压缩判据（不猜 token，读真实用量）**：每轮读响应自带 `usage.prompt_tokens`（免费·精确），预测下一轮将越 `0.8 ×（窗口−保留输出−余量 65 536）` 即触发；触发后**先落盘**——注入「压缩前请写 memory」提示，agent 把续命所需状态写进文件记忆——再把老段浓缩为单条摘要 checkpoint、保留近 16%；缓存重建一次是压缩的固有代价，也是会话要分集的原因。兜底：单轮超窗→大工具结果落盘 spill＋截断重试。对话集结束直接归档不经压缩；跨集连续性由 ②③ 文件记忆兜底。数值起点照抄 DSH 压缩器（0.8/16%/65 536），实测后调。

## 3. 内核模块划分（GAH 目录即模块，无插件系统）

```
gah/（Node/TS，新仓库或 GoodyBox/tools/gah）
├── src/config/          # 一个 JSON 配置：providers/ports/roots/toggles
├── src/provider/        # OpenAI 兼容统一客户端：SSE 流式+工具调用增量累积+重试
│   └── presets          # deepseek / glm(open.bigmodel.cn) / openai / custom 云端点；逐商 quirks 表
├── src/loop/            # agent 循环：消息→模型→工具→结果→循环；并行工具调用；轮次超时
├── src/tools/           # 内置工具：fs(根目录围栏)/str_replace/grep(ripgrep)/bash+jobs；工具级截断
├── src/mcp/             # MCP stdio 客户端（官方 SDK）→ goodybox_mcp_server + 未来扩展
├── src/session/         # JSONL 追加式持久化 + 冷恢复 + durable 收件箱（wake 队列）
├── src/compaction/      # token 压力制压缩（起点数值抄 DSH：threshold 0.8 / retain 16%）
├── src/approval/        # 审批 seam：白名单+根目录内写放行，其余→GoodyBox 应答（卡片）或拒绝
├── src/prompt/          # 提示词分层装配：persona + AGENTS.md(cwd 发现，语义照抄 DSH) + 技能摘要 + MEMORY.md 索引
├── src/skills/          # SKILL.md 目录格式（兼容 DSH 格式）
├── src/gateway/         # HTTP 控制面（REST+SSE）：wake/chat/task/answer/feed/session 七组端点；单 token
├── src/questions/       # 提问/延迟决策：挂起无超时，回答经 gateway 回注为新轮
└── web/                 # 极简三视图 UI（对话/动态/任务），流式 Markdown+工具轨迹折叠+问题卡
```

体量预估：内核 ~5-6k 行 TS + UI ~1.5k 行。**-provider 层按场景路由**：自主轮可用便宜模型、对话轮用强模型（配置项，成本纪律）。

### 3.1 GoodyBox 侧对应模块组织（桌面能力同样按模块一等公民组织）

| 模块 | 状态 | 说明 |
|---|---|---|
| **桌面能力模块群** | 现役零改动 | CalendarModule（日历·待办）/ CaptureModule（截图）+ PinModule（贴图）/ SelectionTranslateModule（划词翻译）/ ActivityMonitorModule（活动监控）/ BoxModule（收纳盒）/ SearchModule（全盘秒搜）——各域独立 FeatureModule，注册于 FeatureRegistry，拔插=组合根删一处+CMake 删一目标；域逻辑已在 core 下沉 |
| **GahModule**（新） | 替代 DshModule | GAH 宿主模块：拉起/保活拍/路径认亲/stdout token，代码大量照抄 DshModule 现成实现 |
| **AgentInboxModule / AgentOutboxModule**（新） | P1 | 收件表+排空 / 发件箱+节流+死信角标（见 always-on 计划 §2，形状沿用） |
| 跨模块纪律 | 沿用 | 零 include，只经 AppServices 能力槽；路径走 Paths 单一出口；模板进 DshProvision 同位常量区（后继 GahProvision） |

## 4. Provider 层（用户决议：适配多 API，含 GLM/OpenAI/云）

- 统一走 OpenAI 兼容 `chat.completions` SSE；ProviderConfig=`{id,label,baseURL,apiKeyRef,models[],contextTokens,quirks}`。
- 开箱预设：DeepSeek（api.deepseek.com）/ GLM（open.bigmodel.cn，OpenAI 兼容）/ OpenAI / 自定义 OpenAI 兼容云端点。
- quirks 逐商覆盖：工具调用 id 格式、finish_reason 语义、上下文上限。
- apiKey 经 GoodyBox Settings（ini）→ 环境变量注入 GAH 进程：**凭据不进提示词、不落 GAH 盘**（credentials 文档同规）。
- V 项：DSH `.credentials.yaml`（deepseek-account）格式探明后可选导入，便于无 key 用户无感迁移。

## 5. 复用与消亡清单

**存活**：D1~D6 六决议（框架无关）；goodybox_mcp_server 31 件域工具；GoodyBox 侧骨架形状（收件表/事件源三件/通知/死信角标/Paths/Settings 模式）；验收 A1~A6（对照对象改为 GAH）。
**消亡**：清隐（复用会话后问题不存在）；schedule 版本链与三件套投递（GoodyBox 收件表+定时器接管，三件套语义改由 GoodyBox 定时器驱动 wake）；cookie/token 舞（自家网关单 token）；patch.yml/cordis 预置；R-01 审批口径谜团（审批权威=GoodyBox，白名单自己定）。

## 6. 里程碑（每段一个或一组提交，测试纪律不变）

| 段 | 内容 | 验收 |
|---|---|---|
| M0 行走骨架（1~2 段） | provider 客户端（DeepSeek 预设）+ loop + 1 个内置工具 + JSONL 会话 + 网关 HTTP + GoodyBox 拉起并 wake 一声 | GoodyBox 经网关唤醒 GAH → agent 调工具 → 流式回复可见；ctest 等价 TS 测试起步 |
| M1 内核完备（3~5 段） | MCP 客户端接 31 件域工具；fs/grep/bash 围栏工具；审批 seam+白名单；压缩 v1；技能+AGENTS.md+记忆约定；durable 收件箱 | 域工具全通；越界写被围栏拒；压缩触发正确；断电恢复会话与收件箱无损 |
| M2 交互闭环（2~3 段） | chat/task/question 三原语 + feed；GoodyBox 收件表/发件箱模块换接 GAH 网关；极简三视图 UI；**划词翻译改走 GAH 评估**（用户 2026-12-02 批注点名：翻译与 Agent 统一 key 同源，划词翻译也用本 Agent 做——路由方案届时定） | A3（两小时后提醒）、A5（手动卡<60s）、A6（死信角标）全过 |
| M3 切换与打磨（2~4 段） | GLM/OpenAI 预设实测；性能红线自查（启动/内存/拍回调）；对照 A1~A6 验收清单；真机一周；DSH 退役决策交用户 | A1（会话垃圾=0）、A2（跨轮接续）、A4（围栏有效）全过；用户批准后 DSH 下线（保留安装待定） |

## 7. 风险与对策

1. **压缩摘要质量**：起点抄 DSH 数值+提示词迭代；transcript 全文核对式 dream（P2）兜底记忆腐烂。
2. **流式边界**：并行工具调用增量累积、中断恢复、finish_reason 分支——用协议测试夹具逐个钉。
3. **Windows 围栏降级**：v1 = 工具层根目录围栏+审批权威，如实标注非 OS 级强制；OS ACL 后置（DSH 自己也只是 partial）。
4. **UI 打磨黑洞**：三视图功能冻结清单先行（不做 markdown 编辑器/主题/插件），先能用再好看。
5. **账号凭据迁移**：`.credentials.yaml` 格式探明前不承诺导入；API key 路径 always 可用。
6. **DSH 并存期端口/目录冲突**：GAH 用独立端口与 `%LOCALAPPDATA%/GoodyBox/gah/` 家目录，与 DSH 互不触碰；切换前两套并存。

## 8. 下一步（批准后开工顺序）

1. M0 动工：`tools/gah`（或独立仓，动工时定）脚手架 + DeepSeek provider + loop + 网关；GoodyBox 侧新 `GahModule`（照 DshModule 模式：拉起/stdout token/60s 看门狗——代码大量参照现有实现）。
2. M0 验收演示：GoodyBox 收件表塞一条事件 → GAH 醒来 → 调 goodybox 域工具 → 回复入 feed。
3. 之后按 §6 顺序推进；每段完成更新 handover 当前任务块（T-108 立项后编号顺延）。
