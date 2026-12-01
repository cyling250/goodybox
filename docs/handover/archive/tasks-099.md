# 归档分册：历史任务 T-099（2026-12-01 自主档原文剪切搬移，只增不改）

> 维护智能体：Agent_20261201201000
>（册内仅 T-099 一条；历史索引行属主档历史区，剪切时已归还主档）

### T-099 托管任务投递目标修正：new_once → new（每次投递新建会话）+ 三 prompt 新版 + P-093 断链修复
- **执行智能体**：Agent_20261201194000
- **结果**：✅ 用户查证「执行位置仍是当前关联会话」——读桌面端 app.asar schema 证实 new_once
  语义为「仅首次新建后复用」（T-098 误用，三任务首跑即被桌面端钉死单会话）。修正：注入 target
  改 `new` + `create.cwd` 关联 GoodyBox 默认工作区（injectManagedTask / injectDailyDigestSchedule
  两处）；三个 upgrade 函数加 target 托管升级（new_once / 钉死 session → new；prompt 逐字认托管
  身份，用户改造不动）；prompt 推进 日报 v6 / 月报 v3 / 待办 v4（撤 step-0 补丁——投递天然落在
  新会话，「跑完删除本会话」保留）；待办版本链补录 T-089 真实原始种子（P-093 断链——本机活档停
  在该版从未升级，本次一并带到 v4）。DeepSeek-flash 无需改：cordis.patch.yml agent-default-model
  已钉死 deepseek-flash，调度新会话继承桌面端默认。ctest 全绿（注入/升级/待办三测试加 target
  断言）；双目标重链 19:41 拉起，schedule.json 三任务 19:40 验证已同步为 new
- **相关坑**：P-093 ｜ 需求：对话查证（无独立需求单）｜ 本条自足
