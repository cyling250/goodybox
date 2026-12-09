# 📋 需求单：待办云端同步（腾讯云 + 荣耀手机）

> 2026-12-09 追记：应用户决议（三仓制、CVM 自建确认、Node+TS 确认），完整版见 [20261209-todo-cloud-sync-prd.md](20261209-todo-cloud-sync-prd.md)，冲突处以需求书为准（主要变化：服务端代码从本仓顶层 `sync-server/` 改为独立新仓 goodybox-sync-server；TLS 细化为自建 CA 签 1 年服务器证书）。
> 2026-12-09 讨论定稿，待用户确认后开工（用户令：先讨论，不动手）。
> 背景：GoodyBox 待办与日历任务是同一份存储（`%LOCALAPPDATA%/GoodyBox/calendar/tasks.json`，按日期分桶，`CalendarTaskItem`），目前纯本地；用户以自有腾讯云为中介，实现桌面与手机双端同步。

**一句话目标**：以腾讯云 Ubuntu 22.04 为数据主库自研同步服务，GoodyBox 桌面端与荣耀 Android 原生 App 双客户端双向同步待办；App 自带月历视图＋桌面小组件，到点提醒杀后台可靠。

**场景**：项目开发（长期迭代；三端：云服务端 / Windows 桌面 / Android）

**交付物**：
1. `sync-server/`（Node 24 + TypeScript + node:sqlite，技术形态对齐 gah/）——HTTPS 直出、个人账号体系（注册[邀请码开关]/登录/改密/登录设备查看与吊销）、待办同步 API（游标增量拉 + 批量推 + 删除墓碑）、荣耀推送兜底调度；部署上腾讯云
2. GoodyBox 桌面端同步模块（新功能模块）——双向同步闭环；网络走 QNetworkAccessManager 异步，写回收敛到 CalendarTaskStore 属主链路，不旁路直写 tasks.json
3. 荣耀 Android App（Kotlin）——登录/月历视图（农历、节气观感延续桌面日历）/待办增删改查/到点提醒/桌面小组件；出可直装 APK
4. 设计文档与分期实施计划

**关键约束**：
- 服务器：腾讯云 Ubuntu 22.04，纯 IP 无域名（HTTPS 走自签证书钉进 App；端口 443 直用，纯 IP 无备案问题）
- 手机：仅荣耀一台（Android）
- 一期数据范围：tasks.json 全量条目；同步协议对象带 type 字段，预留后续挂记忆/收件箱等扩展
- Android 构建环境（Android Studio 或 SDK 命令行工具）属工具软件安装，动手前单独向用户确认
- 性能红线沿用项目快照（网络禁入主线程、模块只装配不重活等）

**验收标准**：
1. 手机与桌面互改待办，一个同步周期（分钟级）内互相可见；电脑关机，手机可独立查看与编辑
2. 到点提醒：荣耀机杀后台、重启后仍能弹通知（本地精确闹钟为主 + 荣耀推送兜底，双通道按待办 id 幂等去重）
3. 账号：注册/登录/改密/设备查看与吊销可用，全程 HTTPS
4. 桌面无回归：ctest / vitest 全绿；ai 标记条目不出桌面（不同步到手机）
5. 服务端 SQLite 每日自动快照备份

**AI代决假设**（逐条可推翻）：
1. 栈：Node 24 + TypeScript + node:sqlite（零外部运行时依赖风格延续 gah）；服务端代码放 GoodyBox 仓库顶层 `sync-server/`
2. TLS 由 Node 服务直接提供（不上 Nginx/Caddy 反代）；自签 10 年证书，证书钉进 App（network security config 信任自定义 CA）
3. 同步模型：条目拍平（uuid + 日期 + 字段全集 + deleted 墓碑 + updated_at），账号级单调 rev 游标增量拉取；冲突按条目 LWW（updated_at），墓碑保留 90 天
4. 旧档无 id 条目首次同步前在桌面端补 id；ai 标记条目不同步到手机
5. 手机端改动直接生效（提案制只约束 agent，不约束用户本人操作）
6. App minSdk 26+；自签 APK 直接安装，不上应用市场
7. 单用户自用起步，表结构按多用户设计；注册默认带邀请码开关，防公网扫描注册
8. 荣耀开发者账号（个人实名）由用户注册，荣耀推送集成时使用；推送通道一期只接荣耀

**确认后立即开工，或直接指出要改的条目。**
