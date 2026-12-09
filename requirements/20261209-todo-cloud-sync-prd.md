# GoodyBox 待办云端同步 · 项目开发需求书

- **版本**：v1.0（2026-12-09）
- **状态**：需求已确认；三仓父目录式重构已于 2026-12-09 落地（desktop\mobile\server，用户选定），M1 起正式开发待令
- **关联**：摘要版见 [20261209-todo-cloud-sync.md](20261209-todo-cloud-sync.md)（需求单 v1）；本文档与其冲突处以本文档为准，冲突记录见 §13
- **结论前置**：三端三仓（桌面=现有 GoodyBox 仓；移动端与服务端各建新仓），目录布局=父目录式（F:\GoodyBox 下 desktop\mobile\server 三个子仓）；移动端 Kotlin+Compose，桌面端并入现有 Qt 栈，服务端 Node 24 + TypeScript（用户 12-09 确认）；部署于用户自有腾讯云 CVM（Ubuntu 22.04）自建，不用 CloudBase

---

## 1. 背景与目标

GoodyBox 的待办与日历任务是同一份存储：`%LOCALAPPDATA%/GoodyBox/calendar/tasks.json`，按日期分桶（键 `yyyy-MM-dd`），条目类型 `CalendarTaskItem`（`src/core/calendar/CalendarTaskStore.h:17`）。桌面日历渲染、代办面板、TodoScheduler 到点提醒、MCP todo 五件套读写、T-122 提案裁决，全部围绕这一份数据，目前纯本地。

目标：以用户自有腾讯云 CVM 为数据主库自建同步服务，实现三端形态——

1. **服务端**（新建 goodybox-sync-server）：个人账号体系 + 待办同步 API + 荣耀推送兜底调度；
2. **桌面端**（GoodyBox 仓库内新模块）：待办与云端双向同步；
3. **移动端**（新建 goodybox-mobile，荣耀 Android）：月历视图 + 待办增删改查 + 杀后台可靠的到点提醒 + 桌面小组件。

一句话验收：手机与桌面互改待办分钟级互见，电脑关机手机可独立使用，到点提醒杀后台、重启后仍能弹。

## 2. 范围

**一期（本文档 M0~M5）**：todo 类型数据的双向同步；个人账号（注册/登录/改密/设备管理）；移动端月历 App 与当日待办小组件；本地精确闹钟提醒 + 荣耀推送兜底；服务端部署与备份。

**二期候选（协议已预留，一期不做）**：新数据类型挂 `type` 扩展（GAH 记忆、收件箱等）；CalDAV 口（供系统日历/第三方应用读取）；月历样式小组件；证书轮换自动化；开放多用户注册。

**明确不做**：iOS；应用市场上架；桌面端 GAH 会话/用量等数据的同步；实时在线消息（所有同步均为分钟级节奏）。

## 3. 总体架构

```
[荣耀 Android App]          [GoodyBox 桌面 (Win)]          [curl/脚本]
      │  HTTPS(自签CA,钉扎)        │  HTTPS(QNetworkAccessManager 异步)
      └────────────┬───────────────┴────────────────────────┘
                   ▼
        [goodybox-sync-server @ 腾讯云 CVM]
        Node 24 + TS，node:https 直出 TLS，443 端口
        node:sqlite 单文件库（数据主库）
                   │
        ├─ 账号：注册(邀请码)/登录/改密/设备管理
        ├─ 同步：游标增量拉取 + 幂等批量推送 + 删除墓碑
        └─ 推送兜底：每分钟扫描到期待办 → 荣耀推送通道
```

三条基本原则：

1. **云端是数据主库**，桌面与手机都是客户端，各自离线可用，联网时双向合并。区别于"远程访问桌面"形态。
2. **同步模型 = 条目级 LWW + 单调游标**。每条待办有 uuid、updated_at、删除墓碑；客户端拉取按账号级单调递增 rev 游标增量进行；推送幂等（按 uuid upsert）；冲突按 updated_at 新者胜（条目级，不做字段级），附服务器时钟收编护栏（§5.4）。个人单用户场景下够用且实现简单。
3. **提醒双通道**：待办数据同步到手机本地后，本地 AlarmManager 精确闹钟为主通道；服务端持有全量待办与提醒时间，到期每分钟扫描经荣耀推送补发为兜底通道。两通道通知按待办 uuid 幂等去重。

## 4. 仓库与工程结构

| 端 | 仓库 | 位置 | 技术栈 |
|---|---|---|---|
| 桌面 | goodybox（**现有**，cyling250/goodybox，GPL-3.0） | F:\GoodyBox\desktop（2026-12-09 整仓搬入） | C++17 / Qt 6.8.3 / CMake |
| 移动 | goodybox-mobile（新建，建议私有仓） | F:\GoodyBox\mobile | Kotlin / Jetpack Compose / Gradle |
| 服务 | goodybox-sync-server（新建，建议私有仓） | F:\GoodyBox\server | Node 24 / TypeScript / node:sqlite |

目录草案：

```
goodybox-sync-server/
  src/            # 服务端源码（node:http + node:sqlite + node:crypto，零外部运行时依赖，风格对齐 gah/）
  scripts/        # gen-cert.sh（自签 CA+服务器证书）、backup.sh、deploy.md（部署手册）
  docs/protocol.md  # ★ 同步协议唯一真源（端点、字段、语义、示例），桌面与移动端照此实现
  tests/          # vitest
goodybox-mobile/
  app/            # Android 应用（Compose，单模块起步）
  docs/
GoodyBox（现有仓内）：
  src/core/sync/            # 同步域逻辑（纯逻辑可单测：diff、合并、ai 过滤、补 id、游标状态）
  src/app/modules/sync/     # SyncModule（按新增功能模块 checklist 接入）
  src/ui/settings/          # 设置对话框新增「同步」页
```

约定：协议真源在服务端仓，两端实现如有出入以协议文档为准并回改文档；三仓独立提交，各自 README 写明构建与联调方法。两个新仓的许可证由用户自定（先私有，公开前再补 LICENSE）。

## 5. 服务端需求（goodybox-sync-server）

### 5.1 运行环境与部署

- 腾讯云 CVM，Ubuntu 22.04；Node 24 LTS（与 gah 同版本要求，原生跑 TS 无编译步骤）；轻量规格即可（Node 常驻内存几十 MB 级，1C1G 可用）。
- 进程守护：systemd unit（开机自启、崩溃自动重启）；目录约定 `/opt/goodybox-sync/`（代码、data/、backup/、logs/ 分离）。
- TLS：**自建 CA（10 年）签发服务器证书**（有效期 1 年，脚本可续签），App 与桌面端只钉 CA——日后换证书、换服务器均无需重发客户端。生成脚本 `scripts/gen-cert.sh`（openssl）。
- 端口 443 直用（纯 IP 访问，无域名即无备案问题）；腾讯云安全组放行 443/tcp。
- 升级粒度：git pull + systemd restart（个人自用足够）。

### 5.2 数据库（SQLite，node:sqlite）

表结构草案：

| 表 | 关键列 | 说明 |
|---|---|---|
| users | id, username, pass_hash(scrypt), invite, created_at | 用户；一期实际单用户 |
| devices | id, user_id, name, token_hash, created_at, last_seen, revoked | 登录设备与 token（存哈希不存原文） |
| items | user_id, uuid, type, data(JSON), deleted, updated_at, rev | 同步条目主表；rev 全账号单调递增 |
| push_tokens | user_id, device_id, honor_token, updated_at | 荣耀推送 token 注册表 |
| meta | key, value | 游标基线等 |

### 5.3 账号体系

- 注册：用户名 + 密码 + 邀请码；邀请码经环境变量配置（不硬编码、不入仓），用尽或关闭即停止开放注册（防公网扫描）。
- 登录：成功后签发长期 token（随机 32 字节 hex）并绑定设备（设备名客户端上报）；token 只存哈希。
- 改密：改后吊销除当前设备外的全部会话。
- 设备管理：列表（名称/最近活跃）与逐台吊销。
- 密码哈希用 node:crypto 内置 scrypt；token 比较用常量时间比较（对齐 gah gateway 的 timingSafeEqual 做法）。

### 5.4 同步 API（REST + JSON，路径前缀 /api/v1）

| 方法与路径 | 用途 | 鉴权 |
|---|---|---|
| POST /auth/register | 注册（username/password/invite） | 无（邀请码门槛） |
| POST /auth/login | 登录，返回 token、deviceId | 无 |
| POST /auth/logout | 注销当前 token | token |
| POST /auth/password | 改密并吊销其他会话 | token |
| GET /devices | 登录设备列表 | token |
| DELETE /devices/{id} | 吊销设备 | token |
| GET /sync/pull?cursor=&limit= | 游标增量拉取（含墓碑），返回 changes + 新 cursor | token |
| POST /sync/push | 幂等批量推送，返回逐条 applied 与最新 cursor | token |
| GET /health | 健康检查 | 无 |
| POST /push/register | 上报荣耀推送 token | token |

同步条目 JSON（`type` 一期恒为 `todo`）：

```json
{
  "uuid": "1a2b3c4d",
  "type": "todo",
  "date": "2026-12-09",
  "text": "交月报",
  "title": "",
  "desc": "",
  "done": false,
  "time": "14:30",
  "remindMinutes": 15,
  "deleted": false,
  "updated_at": 1765263000000
}
```

语义细则：

- **推送幂等**：按 uuid upsert；仅当推送条目 updated_at 新于服务端现存记录时应用，否则丢弃该条并回 `applied:false`。客户端时钟偏差护栏：updated_at 晚于服务器当前时间 5 分钟以上的，按服务器时间收编，防止单端时钟跑偏永久压制对端。
- **拉取增量**：只返回 cursor 之后的变更；`limit` 分页；删除以 `deleted:true` 墓碑表达，墓碑保留 90 天后物理清除。
- **错误码**：400 参数错 / 401 未认证或 token 失效 / 403 邀请码错误 / 429 限速 / 500 内部。鉴权与写体对齐 gah 纪律：读体上限、JSON 解析收口、auth 端点限速（约 10 次/分钟/IP）。
- **扩展**：新数据类型 = 新 `type` 值 + `data` 内容约定，pull 可按 type 过滤；协议文档随扩展更新。

### 5.5 荣耀推送兜底

- 服务端每分钟扫描各账号 `type:todo` 条目，对"到点（date+time 减去 remindMinutes，-1 按默认提前量）落在下一分钟"且未删除的条目，经荣耀 Push 服务端 REST API 下发通知（标题/正文取条目，通知 tag 用 uuid 实现与本地通道互斥去重）。
- 客户端登录后经 `POST /push/register` 上报本机荣耀推送 token；服务端凭据（AppID/AppSecret/OAuth）经环境变量注入，不入仓不硬编码。
- 本通道是兜底不是主通道：本地闹钟（§7.5）覆盖绝大多数场景，推送兜底覆盖"闹钟被系统清掉""待办在桌面新增、手机还没来得及拉取"两类情形。

### 5.6 安全与运维

全程 HTTPS；密码 scrypt 哈希；token 存哈希、常量时间比较、吊销即时生效；日志脱敏（不记密码与 token）；每日 cron 对 SQLite 做 `.backup` 快照到 backup/，保留 14 天；logs/ 按大小轮转。

## 6. 桌面端需求（GoodyBox sync 模块）

- **接入**：按"新增功能模块 checklist"新增 SyncModule（模块只装配，重活异步），网络走 QNetworkAccessManager（UpdateDownloader 同款先例），遵守主线程红线。
- **变更检测**：优先在 CalendarTaskStore 既有写路径（set/mergeFrom 等入口）后发脏信号；侵入面大则退回观察 tasks.json + 全量对账 diff（本地条目量级小，全量 diff 成本可忽略）。
- **合并写回**：远端变更按条目级合并进 CalendarTaskStore（不是 mergeFrom 整表替换）；落盘走 QSaveFile 原子写，写回后经既有信号/ExternalSyncWatcher dirty 协议驱动日历重绘；**不旁路直写 tasks.json**（坏档 .bad 自愈纪律，杜绝双写者）。
- **过滤与迁移**：ai 标记条目不推送、拉取侧也不落盘（延续 exportJson/importJson 口径）；旧档空 id 条目在首次同步前本地补 id（同款 8 位 hex 生成）。
- **节奏**：启动后拉取一次；本地变更防抖（约 3 秒）后推送；每 5 分钟定时双向对账；设置页提供"立即同步"。离线时静默退避重试，不打扰。
- **设置 UI**：设置对话框新增「同步」导航页：服务器地址、登录/注册入口、同步状态行（上次同步/游标/待推条数）、立即同步按钮。凭据只存 token 于 GoodyBox.ini（本机文件，与 API Key 同级保护，不入仓库），密码不落盘。
- **回归红线**：ctest 全绿；同步功能开关关闭时行为与现状完全一致。

## 7. 移动端需求（goodybox-mobile，荣耀 Android）

### 7.1 技术栈

Kotlin + Jetpack Compose（UI）；Room（本地库，离线可用）；OkHttp/Retrofit（网络，钉扎自签 CA）；WorkManager（周期同步与离线重试）；DataStore（偏好）；Glance（小组件）；Honor Push SDK（兜底通道）。minSdk 26+，target 最新稳定版；自签 APK 直接安装，不上市场。

### 7.2 页面清单

1. **登录/注册**：服务器地址（默认按部署 IP 预填）、用户名、密码、邀请码（仅注册）、设备名（自动生成可改）。
2. **月历主视图**：月网格（公历大字 + 农历小字 + 节气/节日标记，观感延续桌面日历），每日待办圆点与条数，条目三色状态沿用桌面 TodoScheduler 口径（白=等待、绿=完成、红=超时），今日高亮，左右滑切月，点格进日详情。
3. **日详情/编辑**：当日待办列表（时刻、标题/内容、提醒提前量、完成勾选、删除）；新增与编辑（时刻选择、提醒提前量：跟随默认/不提醒/1..720 分钟、标题、简介）。
4. **设置**：账号信息与退出登录、设备名、立即同步与上次同步时间、提醒权限状态与一键引导（电池优化白名单、荣耀"手机管家→应用启动管理→手动管理"图文指引）、荣耀推送注册状态。

农历/节气/节日为纯算法（自桌面 core/calendar 移植为 Kotlin 纯函数），零网络依赖，并与桌面输出做对拍单测。

### 7.3 提醒（主通道：本地精确闹钟）

- AlarmManager `setExactAndAllowWhileIdle`；Android 12+ 申请精确闹钟权限；开机广播（BOOT_COMPLETED）重排全部未来提醒。
- 通知渠道按提醒重要性配置（响铃 + 横幅）；点击通知进对应日详情。
- 全局默认提醒提前量为设备本地设置（默认与桌面一致 15 分钟），不随待办同步。
- 荣耀适配：首启与设置页引导豁免电池优化（REQUEST_IGNORE_BATTERY_OPTIMIZATIONS + 荣耀启动管理手动允许自启动/后台活动），文案只写荣耀路径。

### 7.4 同步与离线

登录后全量拉取入 Room；前台时本地变更即时推送（防抖数秒），离线写入 outbox 表由 WorkManager（网络可用约束）补推；后台每 15 分钟周期双向对账；下拉刷新手动触发。全部离线功能可用（查看/编辑/勾完成），联网自动补同步。

### 7.5 桌面小组件

Glance 实现"当日待办"小组件（今日日期 + 条目列表 + 完成态勾选），点击进日详情；数据同步后与跨天时刷新。月历样式小组件留二期。

## 8. 数据契约（三端字段映射）

| 桌面 CalendarTaskItem | 同步条目 | 移动端实体 | 说明 |
|---|---|---|---|
| id（8 位 hex） | uuid | id | 同一命名空间；旧档空 id 首次同步前补齐 |
| 日期桶键 yyyy-MM-dd | date | date | 拍平为条目字段 |
| Text | text | text | |
| Done | done | done | |
| Time | time | time | 空 = 全天、不参与提醒 |
| Remind | remindMinutes | remindMinutes | -1 跟随默认 / 0 不提醒 / 1..720 |
| Notified | —（不同步） | 本地列 | 提醒状态是设备本地态 |
| Title | title | title | |
| Desc | desc | desc | |
| Ai | —（不同步） | — | ai 条目不出桌面（exportJson 同口径） |
| — | deleted / updated_at / rev / type | 软删标记 / 本地更新时间 | 协议元字段 |

## 9. 非功能需求

- **安全**：全程 TLS + 证书钉扎（两端钉自建 CA）；凭据零硬编码（邀请码、荣耀凭据、token 哈希不入仓）；auth 限速；写体上限。
- **性能**：个人待办量级（数百条内），同步流量与服务器负载可忽略；桌面同步零主线程阻塞；手机同步不引发可感卡顿。
- **可靠**：推送幂等 + 墓碑 + 指数退避重试；服务器崩溃 systemd 拉起；SQLite 每日快照，恢复流程写进部署手册并演练一次。
- **可观测**：服务端结构化日志（轮转）；两端同步状态可见（桌面状态行、手机设置页）。

## 10. 分期计划与验收

| 期 | 内容 | 验收标准 |
|---|---|---|
| M0 | 三仓初始化 + protocol.md v1 + 本需求书确认 | 新仓建好、协议文档可据此并行开发 |
| M1 | 服务端 MVP（账号+同步 API+TLS+systemd+备份）上机 | curl 脚本全流程通过：注册/登录/推拉/改密/吊销/限速；快照可恢复 |
| M2 | 桌面端 sync 模块 | 与服务器双向闭环；脚本模拟第二客户端对拍；ai 条目不出桌面；ctest 全绿 |
| M3 | 移动端 App | android-emulator 模拟器全流程（登录/月历/增删改查/同步对拍）+ 荣耀真机直装验收 |
| M4 | 提醒可靠性 | 荣耀真机杀后台、重启后到点仍弹；双通道去重实证（依赖荣耀开发者账号；未就绪时先交本地闹钟部分） |
| M5 | 小组件 + 打磨收尾 | 当日小组件可用；三端文档收口；桌面随 GoodyBox 下个版本发版（APK 直装包交付） |

依赖关系：M1 先行；M2/M3 可并行（共用 protocol.md）；M4 依赖 M3 与荣耀开发者账号；M5 收尾。

## 11. 开发环境与工具

- **本机（C 机）**：Node ≥24 已有（gah 同款）；Git Bash；出海代理 127.0.0.1:17890。JDK/Maven 本项目不涉及。
- **android-emulator 插件**：M3 动工首步跑 preflight 核查 Android SDK/AVD 就绪度；**缺项列单经用户确认后再装**（工具软件安装红线），模拟器跑日常开发，荣耀真机做 M3 末与 M4 验收。
- **cloudbase 插件**：本项目不使用（已定 CVM 自建路线）。
- **用户侧待备**：① CVM 的 IP 与 SSH 登录方式（M1 部署时）；② 荣耀开发者账号（个人实名，含应用包名与签名指纹登记，M4 前就绪）。

## 12. 风险与开放问题

| 风险 | 影响 | 对策 |
|---|---|---|
| 荣耀开发者账号未注册 | M4 兜底通道无法联调 | 提前注册；未就绪先交付本地闹钟通道 |
| 证书钉扎的长期轮换 | 换证书怕客户端失效 | 自建 CA 10 年 + 签 1 年服务器证书，续签不动客户端；彻底自动化留二期 |
| 荣耀 MagicOS 后台限制 | 本地闹钟被清 | 白名单引导 + 荣耀推送兜底双保险 |
| 客户端时钟偏差 | LWW 一端永久压制另一端 | 推送时间晚于服务器 5 分钟按服务器时间收编（§5.4） |
| CVM 规格未知（若 1G 内存） | 极小概率内存紧张 | Node 常驻几十 MB 级，1C1G 足够；必要时加 swap |
| 桌面写回与日历重绘联动 | 写回后 UI 不刷新 | 走既有信号/ExternalSyncWatcher dirty 协议，M2 联调专项验证 |

## 13. 决议记录（相对需求单 v1）

| 项 | 需求单 v1（代决） | 本文档（用户决议后） |
|---|---|---|
| 服务端语言 | Node 24 + TS（代决） | **维持**——用户 12-09 确认"要稳定，Node+TS 可以" |
| 部署形态 | CVM 自建（代决） | **维持**——用户选定 CVM 自建，不用 CloudBase |
| 服务端代码位置 | GoodyBox 仓库顶层 `sync-server/` | **推翻**——独立新仓 goodybox-sync-server（三仓制，用户 12-09 提出） |
| 目录布局 | 未涉及 | **新增**——父目录式：F:\GoodyBox 为父目录，下辖 desktop（本仓）、mobile、server 三个独立 git 子仓（用户 12-09 选定；现有仓已整体搬入 desktop\，build 树因 CMake 缓存绝对路径失效已清并全量重链） |
| TLS 反代 | Node 直出 TLS、自签 10 年证书 | **细化**——自建 CA（10 年）签服务器证书（1 年），两端钉 CA，续签无需发版 |
| 其余代决 | 同步模型 LWW/墓碑 90 天、ai 过滤、补 id、提案制边界、minSdk 26+、邀请码注册、荣耀单通道 | **继承**，详见 §5~§8 |
