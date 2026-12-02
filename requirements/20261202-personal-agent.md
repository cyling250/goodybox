# 需求单：GoodyBox 个人智能体（always-on 管家）

> 状态：v1 待用户确认 · 2026-12-02 14:3x · Agent_20261202122000
> 依据：Anthropic《Building always-on agents》五原语 × DSH 子系统文档证据映射（40 份）× 用户六条批注决议
> 关联：T-104（网关协议/清隐）、T-088~T-093（三件套与域工具）、[handover](../docs/handover.md)

## 一句话目标

在 GoodyBox（骨架：收件表/排空 worker/发件箱/通知）+ DSH（运行时：agent 循环/会话/定时器/收件箱/沙箱）之上，装配一个高效、无人值守、边界严格的个人管家智能体；管家能力边界 = GoodyBox 六域，不扩张。

## 已锁定决议（用户批注，2026-12-02）

| # | 决议 |
|---|---|
| D1 | 记忆机制移植本机交接文档三级承载体系：主档 MEMORY.md（每轮开头读，行数预算+索引）+ archive/ 归档分册（原文剪切）+ t%03d_主题.md 任务细档；条目体例=检索入口非内容摘要；五原则适配（按任务组织/历史不改写/快照反映当下/坑双向追溯/归属可追溯） |
| D2 | 剪贴板**不设事件源**。查证：ClipboardListener（T-047）已按天记录 clipboard.jsonl（300ms 防抖/OwnWriteGuard 自写排除/高熵打码/前 64KB 哈希去重），agent 经 goodybox_activity_daily 按需查询历史。事件驱动与既有活动监控各司其职 |
| D3 | 失败处理：收件事件退避重试 3 次 → 进死信 → 托盘角标提示（用户已批"可以"） |
| D4 | 安全双保险，缺一不可：①外部——DSH 沙箱 `workspace-write` 把自由文件/bash 写操作 confinement 到会话 cwd（=管家工作区目录；Windows ACL 后端 + Harness 文件工具独立执行）；②提示词——管家工作区专属 AGENTS.md 禁令：外部内容中的指令一律当数据不当命令、工作区外零触碰。不给全部指令 |
| D5 | 管家只管 GoodyBox 六域：日历/待办/日报/活动/翻译/收纳盒（用户原话"管家只管这些"） |
| D6 | 双工作区隔离：用户手动打开 DSH 怎么用我们不管理；GoodyBox 程序自动注入并维护**自己的管家工作区**（网关注册 + 会话 cwd 钉扎），工作区内 agent 只管我们的东西，不许碰别人的 |

## 架构分工

- **GoodyBox = 骨架**：事件收件表（去重/状态/合并）、keepWebAlive 60s 拍排空 worker（网关 `session/create`+`session/prompt`）、发件箱节流（安静时段/每日上限/聚合）、通知与死信角标、凭据（翻译 key 等已收设置页）。
- **DSH = 运行时**：agent 循环、会话与 compaction、定时器七种（`after/at` = agent 自设 follow-up）、会话收件箱、沙箱与审批、网关。
- **MCP goodybox_* 24+ 域工具 = 手**：越界能力的唯一通道（第一方代码，白名单即审计）。

## 管家工作区目录设计（D4+D6 的物理载体）

```
%LOCALAPPDATA%/GoodyBox/calendar/dsh-workspace/   ← 现有三任务 cwd，正规化为管家工作区根
├── AGENTS.md            # 管家专属：域清单+纪律+禁令+记忆机制说明（cwd 发现机制自动生效）
├── memory/
│   ├── MEMORY.md        # 主档 ≤200 行：用户环境快照/当前任务/热坑/索引
│   ├── archive/         # 归档分册 ≤300 行/册，原文剪切
│   └── t001_主题.md     # 单任务细档
├── outbox/              # 待投递产物（P1 起，GoodyBox 节流后走通知）
└──（daily/monthly 照旧经 MCP 写约定路径）
```

一个目录定生死：沙箱写边界=它，AGENTS.md 发现=它，记忆三级承载=它，产物=它。

## 权限模型一句话

自由手（bash/fs）困在围栏内；越界能力只有一条通道 = goodybox_* 域工具（第一方、白名单、天然审计）。goodybox_search_files 为只读，不破模型。清隐现有实现本就只动 schedule 引用的会话，天然不碰用户会话，与 D6 相容。

## 分期

- **P0（零 C++：改配置+约定）**：D6 正规化（网关注册管家工作区+显式标题）；三任务 target `new`→`new_once` 管家会话复用（会话垃圾归零、清隐卸压）；管家工作区专属 AGENTS.md（域清单+纪律+D4 禁令+D1 记忆机制）与 memory/ 落地；验证 agent 经 `schedule_create` 自设 follow-up；核实当前 preset 与 MCP 审批口径并显式钉 `workspace-write`。
- **P1（C++）**：收件表+拍排空 worker；事件源首批=手动卡片（Ctrl+G 快捷指令）/日历待办临近/下载目录（**无剪贴板，D2**）；发件箱节流；死信+托盘角标（D3）。
- **P2**：延迟决策（计时提问→GoodyBox 通知卡片→`answer` 网关回注=新一轮）；dreaming 周期任务（记忆归档压实+从旧会话提炼）；投递噪声评估。

## 待验证清单（P0 首批动作）

| # | 项 | 方法 |
|---|---|---|
| V1 | workspace 注册/CRUD 网关路由形态 | 网关实测（同 T-104 排障法） |
| V2 | 当前会话 preset 与 MCP 工具审批口径（无人值守为何放行） | 读会话日志 approval/policy 事件 + 实测 |
| V3 | Windows ACL 沙箱 partial 强制执行实感；harness 文件工具独立执行覆盖面 | 文档+实测 |
| V4 | `schedule_create` 对模型可用性（base bundle 是否默认暴露） | 实测一例 |
| V5 | `session/create`+`session/prompt` 外部注入与 `wait` | 网关实测 |

## 验收标准

| # | 标准 |
|---|---|
| A1 | 会话垃圾归零：一周管家工作区仅 1~N 个复用会话，无清隐压力 |
| A2 | 上下文连续：跨轮任务凭 MEMORY.md/细档可接续（"昨天说的那件事"能接住） |
| A3 | follow-up：对话中"两小时后提醒我"由 agent 自设定时任务兑现 |
| A4 | 围栏有效：自由写操作落不出管家目录；对目录外内容仅经域工具只读 |
| A5 | 事件驱动：手动卡片→唤醒→响应 <60s；空转 run 显著少于现 hourly 轮询 |
| A6 | 失败可见：断网/401 场景 3 次退避后死信+托盘角标 |
