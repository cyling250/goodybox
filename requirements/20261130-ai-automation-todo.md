# 📋 需求单：AI 自动化记录与待办管理（T-089）

**一句话目标**：记录任务升全天每小时（只做本日记录）、月报探查独立成任务（每天 4:00，只记本日之前）、新增待办自动管理任务（每小时，设置开关默认开）、代办三色渲染（白等待/绿完成/红超时）。

**场景**：项目开发（GoodyBox dsh 调度预置 + 日历渲染）

**交付物**：
1. `core/settings`：`dsh/todoAutoManage` 键（默认 true）+ getter/setter
2. `core/calendar/TodoScheduler`：`TodoVisualState` 枚举 + `todoVisualState()` 纯函数（完成态优先 → 往日未完成/今日超时 = Overdue → Waiting），格子与面板渲染共用
3. `ui/calendar`：CalendarRenderer 格子事件行 + CalendarTodoPanel 面板行三色渲染
4. `app/modules/dsh/DshProvision`：
   - 日报任务 prompt v4（全天 `0 * * * *`、只做本日记录增量、本小时无数据一句话跳过、月报步骤撤除）——版本序列追加，旧版逐字保留
   - 新增月报探查任务 `goodybox-monthly-probe`（cron `0 4 * * *`：补收当月月报缺漏的本日之前日报，绝不写本日）
   - 新增待办自动管理任务 `goodybox-todo-automanage`（cron `0 * * * *`：从活动/记录推断代办线索，增删改查，宁少勿滥）
   - 同步纯函数：托管日报任务 v3→v4 升级（prompt+expression 同升）+ 追加月报/待办任务 + 按开关增删待办任务
   - AGENTS.md 基线更新：月报只记本日之前 + 每天首次被唤起自检月报缺漏
5. `DshModule`/`AppServices`：`dshSyncTodoAutoManage` 槽（设置切换即时同步 schedule.json；桌面端运行中跳过，下次启动补）
6. `ui/settings`：DeepSeek Harness 页「待办自动管理」开关卡（默认开）
7. `tests`：todoVisualState 状态矩阵用例 + DshProvision 注入/升级/开关同步用例
8. README + handover + 提交

**关键约束**：schedule.json 是 dsh 桌面端数据文件——桌面端运行中一律跳过同步（既有纪律，运行中写会被其内存注册表覆盖）；prompt 旧版逐字保留（版本化比对）；只动托管任务（与已知旧版逐字相等才升），用户改造不动；待办任务开关关=移除、开=注入（幂等，不动用户其它任务）。

**验收标准**：ctest 全绿（DshProvision 用例扩展 + 状态矩阵）+ build-check 0 编译警告；真机：下次 dsh 会话可见三条自动化任务、日历格子与代办面板三色正确、开关切换生效。

**AI代决假设**（用户可随时推翻）：
1. 全天每小时 = cron `0 * * * *`（记录与待办两任务同窗）；「发现空的自动停」落为 prompt 纪律：本小时无活动数据/无待办变化 → 只回一句说明、不写文件、不动代办
2. 「月报每天 4:00 或当日第一次开机做」= cron `0 4 * * *` 任务 + AGENTS.md 纪律（每天首次被唤起自检月报缺漏并补）双覆盖；GoodyBox 不做开机补投递（无 IPC 且桌面端运行中不可写 schedule.json）
3. 原日报任务 v3 的「月报滚动」步骤随 v4 撤除——月报职责移交月报任务（用户明确「全天只跑当日记录，不要做当月记录」）
4. v3→v4 升级连带触发表达式升级（`0 9-21 * * *` → `0 * * * *`）与标题不变；仅托管任务适用
5. 全新用户种子：一次注入三条任务；已种用户走同步函数逐条补
6. 待办自动管理 prompt 纪律：宁少勿滥、先查后写防重复、单次新增 ≤5、只动有证据的代办、日期自行推断（无明确时间不写 time=全天）
7. 颜色值：等待=白(236,236,236)、完成=绿(134,226,162)+删除线、超时=红(255,107,107)；格子与面板同口径
8. 完成态优先于超时态（往日已完成=绿、往日未完成=红）——按用户本轮裁决推翻原需求单字面
9. 开关切换时桌面端在跑：Settings 即时写、schedule 同步推迟到下次 GoodyBox 启动（既有预置纪律，qInfo 留痕）
