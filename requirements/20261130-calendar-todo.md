# 📋 需求单：桌面日历代办系统（双击弹窗改代办 + 提醒 + AGENT 接口）

**一句话目标**：双击日历弹出代办列表（新增/勾选完成/删除/时间显示/提前量提醒弹窗），AGENT 经 MCP 工具完整操作代办。

**场景**：项目开发（GoodyBox C++17/Qt 6.8 桌面应用，日历模块功能升级）

**交付物**：
1. `core/calendar`：CalendarTaskItem 扩展（id / remindMinutes / notified，向后兼容）+ TodoScheduler 纯逻辑（给定时刻 → 到期代办清单）
2. `ui/calendar`：CalendarEventEditor 重做为代办列表面板（每行：复选框完成/文本划线/时间/提醒标记/删除；底部新增行）
3. `app`：提醒调度器（30s 轻定时 + calendar.dirty 重扫 + 置顶可操作弹窗：标记完成/稍后10分钟/关闭）
4. `mcpserver`：poptools_todo_list / todo_add / todo_complete / todo_delete / todo_edit 五件（域工具注册表追加）
5. `core/settings`：全局默认提醒提前量（设置页桌面日历区可改）
6. `tests`：存储新字段兼容 + 调度决策纯函数用例，ctest 全绿

**关键约束**：旧 JSON 数据无损（缺字段=默认值）；构建验证走 build-check 旁路（P-081，不碰运行中的 build/Release）；性能红线（提醒 tick 30s 常驻轻定时器，对齐现有秒级时钟先例）；MCP 写入走既有 calendar.dirty 协议。

**验收标准**：双击格子出代办列表，增/删/勾完成即时生效且重启仍在；有时间的代办到期前按提前量弹置顶窗（完成/稍后/关闭可操作）；MCP 五工具冒烟通过；0 编译警告 ctest 全绿。

**AI代决假设**（用户可随时推翻）：
1. 无时间代办 = 全天待办，不参与提醒；只有带 HH:mm 的才提醒
2. MCP 旧 calendar_task_add/delete/tasks_get 三件保留兼容（写入无时间代办），新增 todo_* 五件
3. 「稍后提醒」= 运行时内存 snooze 10 分钟，不改用户存储
4. 应用关闭期间错过的提醒：启动扫描补弹一次（到期且未完成且未提醒过的）
5. 完成代办划线保留原位，换日后不再显示（数据保留不删）
6. 日历格子 show_events 渲染同步划线显示完成态
7. 提前量 0 = 该条不提醒；负值非法按 0 处理
8. 条目 id：新增自动生成短随机 id；旧数据无 id 时 MCP 按 id 操作不到可回退文本子串匹配
9. 多条同时到期 → 队列依次弹窗，不并发轰炸

确认后立即开工，或直接指出要改的条目。
