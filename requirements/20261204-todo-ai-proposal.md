# 📋 需求单：T-122 AI 待办标记与提案裁决

**一句话目标**：AI 生成的待办带标记且不在日历显示；AI 对待办的增删改一律先生成提案并弹桌面裁决对话框（ZCode 提问式），用户逐条认可/保留/补充后生效。

**场景**：项目开发——接手 GoodyBox（T-121 诊断后的功能增强，用户指令+三条批注定案）

**交付物**：
1. `CalendarTaskItem.ai` 字段（JSON "ai"）+ 全链 JSON 往返；**MCP `todo_add` server 端强制打标**（不依赖提示词）；日历渲染/代办面板/内容搜索/提醒扫描过滤 ai 条目（不显示不弹提醒，写路径全量读改写不丢 ai 条目）；`todo_list` 输出 ai 标记。
2. **提案制**：`goodybox_todo_add/complete/delete/edit` 四改类工具不再直接落盘——`reason` 必填（缺则 isError 让模型自纠）→ 写提案文件（`agent/todo-proposals/<id>.json`，core 共用协议）→ touch `todo-proposal.dirty`；工具即时返回"提案已提交待裁决"。`todo_list` 只读不弹（裁量：无副作用不打扰）。
3. **桌面裁决对话框 `TodoProposalDialog`**（ui/calendar）：ZCode 提问式——逐条卡片（操作徽章+条目内容+**原因**），每条【认可】【继续保留】＋【其他提示】输入框；watcher 新信号 `todoProposalsDirty` → MainWindow 防抖 5s 聚合弹窗；认可由桌面直接落盘（add 强制 ai=true），「其他提示」文字经 `submitAgentEvent` 回注 agent；48h 过期提案自动清理。
4. **kTodoPrompt 重写**：删「宁少勿滥」倾向（批注 1：按真实合理需求管理）；加防幻觉"任何增删改后必须再调 todo_list 复核并引用条目 id"（批注 2）；加"对照活动数据判断用户是否已完成待办，明显已完成的提案标记完成附证据；用户条目绝不直接删改，一律提案"（批注 3：用户的待办不删）。

**关键约束**：用户自己的待办只能经提案+认可后改动；AI 条目对用户不可见（渲染/提醒全滤）；跨进程协议 core 单一实现（mcpserver/桌面共用）；旧档兼容（无 ai 字段=false）。

**验收标准**：build 0 警 + ctest 全绿（todo 用例改提案制断言 + apply/过滤新用例）；生产重链重启；提案→弹窗→认可落盘 / 保留丢弃 / 其他提示回注 全链手工验证。

**AI 代决假设**：①`todo_list` 不弹对话框（只读无副作用）②agent run 不阻塞等裁决（提案即返回，用户裁决由桌面执行，意见经回注传达）③同 run 多提案由防抖聚合成一个对话框 ④AI 记号数据层即可（用户不可见，agent 经 todo_list 的 ai 字段识别自己的条目）。
