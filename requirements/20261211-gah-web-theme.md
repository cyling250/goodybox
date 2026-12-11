# 需求单：T-139 GAH 网页主题化 + 六条真机反馈（2026-12-11）

**一句话目标**：①配色下拉删色示例（渲染坏）②③GAH 网页配色跟随应用主题（颜色模式浅/深 + 方向 accent）④技能页「全文」展开后收不回修掉⑤GAH 网页解释性话语收 ⓘ 悬停⑥收件箱撤派活入口（派活走对话）。

**交付物**：
1. 桌面：配色方向下拉删色块图标（纯文字项）；GahModule 落 `GAH_HOME/ui-theme.json`（mode/accent/accentHover/accentSoft/onAccent，来自颜色模式+方向 token），启动与 settingsChanged 时重写
2. gah gateway：`GET /ui/theme` 回 ui-theme.json 内容（缺文件回 dark 默认）
3. web：浅/深双主题 CSS 块（dark=现值；light=Win11 Fluent light 中性色）+ accent 系变量自 /ui/theme 注入；技能页「全文」收起时隐藏外挂 pre；解释性 `.muted` 长文案收 ⓘ（圆圈+info 图标 + 原生 title）；收件箱撤派活输入行（textarea/按钮/说明行），保留 source=manual 过滤项与既有手动件
**验收**：vitest+tsc 绿、build 0 警、ctest 149 绿；真机——切颜色模式重开网页看浅/深、四方向 accent 生效、全文可收、ⓘ 悬停出细节、收件箱无派活入口。

**AI代决假设**：
- 网页浅色中性色=Win11 Fluent light 官方值（bg #F3F3F3/卡 #FFFFFF/描边 #E4E4E4 等），accent 系走注入值（随方向）；不逐方向做网页中性色
- 主题通道=ui-theme.json 文件（settingsChanged 即重写），网页加载时取一次 + 15s 轮询跟随（T-139b：选主题后 GAH 网页仍旧蓝——根因=主按钮 --accent-strong 未注入，补 accentStrong 系下发+网页轮询，旧蓝彻底清除）
- ⓘ 收编范围=GAH 网页各页 `.muted` 解释性长文案（技能/收件箱/MCP/任务/上下文/用量），短标签与格式串不动
- 派活入口只撤 UI；/wake 端点与 ManualCommandCard（Ctrl+Alt+G 原生卡）保留

**T-139c 追加（用户批注「内部工具不应该放在这里，AI 用的东西都放到 GAH 界面」）**：
- 原生设置「内部工具」页整体撤除（顺带消 fromLatin1 读 UTF-8 中文标题的乱码）
- 管理面迁 GAH 网页 MCP 页：模块分组卡 + 逐工具开关
- 门禁存储自 GoodyBox.ini（Settings cliToolEnabled）迁 `GAH_HOME/ui-cli-tools.json`（{"disabled":[短名…]}，gateway /cli/toggle 读写、CLI 现读即生效）；GOODYBOX_CLI 环境变量缺省回落 Paths::gahHome()
- 域工具描述符补 module 字段（CLI tools 输出可分组）
