# GoodyBox 跨端 UI 设计系统与布局规范（v1.1）

> 适用范围：**GAH 管家网页（Web）**、**GoodyBox Windows 桌面端（Qt 6 Fluent）**、**GoodyBox Android 移动端（Jetpack Compose）**。
> 本规范吸收 2025–2026 前沿设计体系精髓（W3C DTCG 三层 Token 架构、Apple Liquid Glass / Fluent 2 分层材质、Bento 模块化信息密度、Linear/Raycast 命令优先交互、Agentic AI 工作台范式），并与 GoodyBox 既有的**四方向国风现代配色**深度融合，供后续所有新界面与组件直接复用。

---

## 1. 设计原则（Five Core Principles）

1. **克制清晰（Calm Clarity）**：先建立清晰的信息层级，再施加装饰；禁止无意义的硬编码彩色、粗硬边框或冗余说明段落（长解释统一收进 `ⓘ` 轻提示或次级副标题）。
2. **材质纵深（Layered Materiality）**：用四层语义表面（L0 画布 / L1 导航轨 / L2 卡片 / L3 半透明浮层）配合 `1px` hairline 描边与**顶沿 `1px` 镜面高光（`--specular: inset 0 1px 0`）**区分层级，替代扁平堆砌或厚重黑影。
3. **数据直觉（Structured Density）**：高密度指标采用 **Bento KPI 网格 + `tabular-nums` 等宽数字**，扫一眼即得状态；避免把多个关键指标挤成一句难读的纯文本。
4. **键盘优先（Command-First Ergonomics）**：所有高频切换与动作同时支持鼠标与键盘（`Ctrl+K` 命令面板、`/` 快速聚焦、`↑↓` 导航、`Esc` 安全收起），中文 Windows IME 组合态（`isComposing`）永不误触发发送。
5. **动效节制（Purposeful Motion）**：动画只服务于空间连续性与操作反馈，仅驱动 GPU 合成属性（`transform` / `opacity`）；系统开启「减少动态（`prefers-reduced-motion` / `SPI_GETCLIENTAREAANIMATION`）」时所有常规转场时长归零，直达终态。

---

## 2. 三层 Design Token 架构（对齐 W3C DTCG 规范）

所有界面严禁在业务视图中硬编码色值（如 `#3b82f6`、`#333`）或随意拼写圆角/时长，统一通过语义 Token 引用：

| 层级 | 职责 | 示例 |
|---|---|---|
| **L1 Primitive（基础盘）** | 四方向 × 明暗八套色值真源（`paper` 宣纸墨朱 / `pine` 松烟青瓷 / `gilt` 黛夜鎏金 / `dusk` 暮山紫） | `FluentTheme.cpp` 八套色表（唯一事实源） |
| **L2 Semantic（语义层）** | 与具体配色解耦的表面、文字、状态与材质语义 | `--bg`, `--panel`, `--accent`, `--ok`, `--err`, `--ring-focus` |
| **L3 Component（组件层）** | 特定组件的结构与交互契约 | `.chat-composer`, `.view-head`, `.bento-kpi`, `.cmdk-modal` |

### 2.1 跨三端 Token 映射表（唯一对照表）

| 语义角色 | GAH Web (CSS Var) | Qt Desktop (`FluentTokens`) | Android Compose (`GoodyPalette`) | 使用规范 |
|---|---|---|---|---|
| L0 窗体底色 | `--bg` | `t.bgBase` | `surface` | 主内容画布 |
| L1 侧栏/凹槽底 | `--subtle` | `t.bgSubtle` | `surfaceContainerLow` | 侧边栏、代码块、子卡 |
| L2 卡片表面 | `--panel` | `t.bgCard` | `surfaceContainer` | 信息卡片、设置分区 |
| L2 卡片/项悬停 | `--hover` | `t.ctrlHover` | `surfaceContainerHigh` | 列表项/按钮悬停反馈 |
| 细描边 / 分隔线 | `--line` / `--divider` | `t.cardStroke` / `t.divider` | `outlineVariant` | `1px` hairline 分层边界 |
| 主 / 次 / 三级文字 | `--fg` / `--dim2` / `--dim` | `textPrimary` / `Secondary` / `Tertiary` | `onSurface` / `onSurfaceVariant` | 正文 ≥ 4.5:1 (WCAG AA) |
| 主题强调色 | `--accent` / `--accent-soft` | `t.accent` / `t.accentSoft` | `primary` / `primaryContainer` | 激活指示、焦点光晕、数据柱 |
| 主按钮底/字 | `--accent-strong` / `--on-accent` | `t.accent` / `t.onAccent` | `primary` / `onPrimary` | 深色亮 accent 上配墨字 `#1C1A17` |
| 成功 / 错误语义 | `--ok` / `--err` | `t.successText` / `t.errText` | `tertiary` / `error` | 状态点、徽章、告警 |

### 2.2 间距、圆角与排版刻度

- **空间网格**：严格采用 `4px` 基步进（常用：`4 / 8 / 12 / 16 / 20 / 24 / 28 / 32px`）。
- **控件高度统一（`--ctrl-h: 36px`）**：所有单行 `<input>`、`<select>`、主/次按钮统一为 `36px` 高度（纵向 `.field` 内控件显式 `flex: none; width: 100%` 防列向压缩；表格行内次级危险钮统一 `.btn-sm` `28px`），杜绝同行控件高低错位；复选框统一走主题自定义样式并声明 `color-scheme: dark / light`，消除暗色下原生白方框与浅灰滚动条；代码块与日志 `<pre>` 统一 `word-break: normal; overflow-wrap: anywhere;` 防止英文标识符腰斩断词。
- **连续圆角刻度**：
  - 小型标签/胶囊：`999px`（Full Pill）
  - 控件（输入框/下拉/普通按钮）：Web `10px` · Qt `6px` · Mobile `10dp`
  - 子卡片 / 浮层菜单：Web `12px` · Qt `10px` · Mobile `12dp`
  - 主分区卡片 / 一体式输入卡 / 命令面板：Web `16px` · Qt `12px` · Mobile `16dp`
- **字体栈与层级**：
  - 字体栈：`"Segoe UI Variable Text", "Segoe UI", "Microsoft YaHei UI", sans-serif`；等宽：`Consolas, ui-monospace, monospace`
  - 问候主标：`32–34px / 700 / -0.025em`
  - 视图页眉标题（`.view-head h2`）：`20px / 650 / -0.02em`
  - 卡片标题：`13.5–15px / 600`
  - 正文：`14px / 1.6`；辅助/标签：`11.5–12px`
  - **数字纪律**：所有金额、Token 计数、百分比、时间戳、页码一律启用 `font-variant-numeric: tabular-nums`。

---

## 3. 现代布局蓝图（Reusable Layout Patterns）

### 3.1 应用壳层（Navigation Rail + Fluid Content）
- 左侧固定导航轨（Web `216px` / Qt `210px`），顶置品牌标识与带搜索图标的快捷命令入口（`Ctrl+K`），中置分区导航（**15px 单色线性 SVG 图标** + 标签 + 弹性侧划线物理签名交互），底置实时连接状态指示与当前激活模型徽章（点击直达模型设置）。
- 右侧内容区最大阅读宽度 `880px` 居中，顶部可附极淡（≤6% 透明度）accent 径向环境微光增强暗色层次；滚动条统一为 `6–8px` 透明轨道胶囊样式。

### 3.2 视图页眉与卡片分组契约（`.view-head` / `.split-2` / `.field-grid`）
- 除沉浸式 `对话` 视图外，所有管理视图顶部必须有统一页眉：左侧 `标题 + 一行核心定位副标`，右侧放全局操作按钮，消除页面直接裸露卡片的突兀感。
- **逻辑分区与对称密度**：并列低高度同类卡片（如内置定时双卡、记忆文件与落盘文件）使用 `.split-2` 自适应双列网格，避免纵向拉长；高频工具门禁列表采用双列 Bento 卡网（`.mcp-grid`）；表单字段使用 `.field-grid` + 显式 `<label>`，禁止仅靠 `placeholder`/`title` 猜测字段含义；空态统一采用 `.empty-state` 轻虚线居中引导卡。

### 3.3 Agentic AI 对话工作台（Hero → Stream）
- **空态（Hero）**：垂直居中呈现「日期轻胶囊眉标 → 分时主问候 → 一行情绪副标」三段编辑级排版；下方为**两段式一体浮层输入卡**（`.chat-composer`：上层全宽呼吸文本域，下层安静内嵌当前激活模型胶囊 + 快捷键提示 + 带向上箭头图标的发送钮，彻底消除框外散落提示与空框感）；最下方为与输入卡等宽齐平的**对称 2×2 意图快捷卡片**（图标 + 标题 + 简短副标），消除 3+1 孤儿换行。
- **活跃态（Stream）**：用户消息右对齐低透 accent 气泡（右下轻切角 `16px 16px 5px 16px` + 极淡描边），AI 回复全宽文档排版（`line-height: 1.7`，代码块带 hairline 描边与可折叠工具活动条），底部吸附紧凑版两段式输入卡（`.chat-composer.compact`）。

### 3.4 Bento KPI 指标条（`.bento-grid`）
- 关键运行状态（如今日费用/预算、请求数、缓存命中率、上下文窗口用量）必须使用 `grid-template-columns: repeat(auto-fit, minmax(145px, 1fr))` 的 Bento 单元卡片呈现：上方 `11px` 次级标签、下方 `18–20px` `tabular-nums` 粗体数值与主题色进度条，窄屏自动折行零溢出。

### 3.5 Liquid Glass 命令面板（`Ctrl+K` / `Cmd+K`）
- 浮层模态采用 `backdrop-filter: blur(18px) saturate(1.25)` 半透明材质（低配/不支持时自动回退至不透明 `var(--panel)`）+ `var(--shadow-float)` 纵深阴影。
- 支持拼音/关键字实时过滤、键盘 `↑/↓` 移动、`Enter` 执行、`Esc` 退出，并保持焦点管理无逃逸。

---

## 4. 动效与无障碍契约（Motion & A11y）

| Token | Web CSS | Qt `Motion.h` | Android `Motion.kt` | 用途 |
|---|---|---|---|---|
| Fast | `180ms` | `180ms` | `180ms` | hover、按压、开关、边框聚焦 |
| Base | `360ms` | `360ms` | `360ms` | 卡片/消息入场、面板淡入、进度条 |
| Slow | `550ms` | `550ms` | `550ms` | 首屏 Hero 入场、大视口切换 |
| Decel | `cubic-bezier(0.16,1,0.3,1)` | `OutQuint/Bezier` | `CubicBezierEasing(0.16f,1f,0.3f,1f)` | 入场平滑减速落定 |
| Spring | `cubic-bezier(0.34,1.24,0.64,1)` | 轻阻尼弹簧 | Spring | 开关滑块、按钮微反馈（禁多次弹跳） |

- **强制豁免**：双弹簧弹性侧划线（`SETTLE_MS=850ms`）是 GoodyBox 跨 Web/Qt 的物理签名交互，纳入 `reduced-motion` 直达终态，但不压缩其正常物理周期。
- **无障碍底线**：`:focus-visible` 2px `var(--accent)` 外圈；表单 `.row` 必须 `flex-wrap: wrap` 且输入控件设 `min-width: 0`，确保 640px 窄分屏下零横向溢出；中文输入法 `e.isComposing` 拦截防误发。

---

## 5. 新界面/组件复用验收清单（PR Review Checklist）

- [ ] **零硬编码色值**：所有颜色来自语义 Token，在「宣纸墨朱 / 松烟青瓷 / 黛夜鎏金 / 暮山紫」× 浅/深八套下均满足 AA 对比度。
- [ ] **页面结构完整**：管理视图含 `.view-head` 标题与定位副标；指标类信息采用 Bento KPI 网格与 `tabular-nums`。
- [ ] **窄屏响应式安全**：640px 宽分屏下无横向滚动条、按钮与输入框无裁切溢出。
- [ ] **键盘与输入法友好**：支持 Tab 焦点环、快捷键不抢输入框、中文 IME 上屏不误触提交。
- [ ] **动态减弱兜底**：开启系统「减少动态」后无晕动位移，所有内容仍 100% 可见可用。
