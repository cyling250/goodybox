# GoodyBox

> Windows 全局实用小工具箱：截图、贴图、离线 OCR、大模型翻译、活动监控、自研智能体管家、桌面日历与代办提醒、收纳盒、全盘文件秒搜，更多小工具持续加入

[![License](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C)
![Qt 6.8](https://img.shields.io/badge/Qt-6.8.3-41CD52)
![OCR](https://img.shields.io/badge/OCR-RapidOCR%20onnx-5C3EE8)

GoodyBox 是一个常驻系统托盘的 Windows 智能管家工具箱——热键一按，工具就「Pop」地弹出来，AI 管家随叫随到。当前内置**全场景截图、贴图、本地离线 OCR 文字识别与大模型翻译、活动监控、GAH 自研智能体管家（always-on：事件唤醒/七栏目网页/29 件域工具/自定义 MCP）、桌面日历与代办提醒、桌面收纳盒、截图历史、全盘文件秒搜**，持续新增小工具。

**适合谁用**：需要截图 + 文字识别 + 翻译的开发者、学生、办公人员；偏好离线 OCR 和私有 API 部署的用户。

---

## 功能特性

| 功能 | 说明 | 快捷键 |
|------|------|--------|
| **区域截图** | 多屏拼接捕捉，支持标注工具栏（矩形/椭圆/箭头/文字/马赛克等） | `F1` |
| **贴图** | 将截图钉到屏幕上，支持拖动/滚轮缩放/右键清除 | `F3` |
| **OCR 文字识别** | 本地离线 RapidOCR，识别文字以文本框覆盖到画布，或打开文字栏面板 | 截图工具栏 扫描/译 按钮 |
| **二维码识别** | 选区内二维码（支持一图多码），内容弹窗展示并复制到剪贴板 | 截图工具栏 码 按钮 |
| **大模型翻译** | 支持 OpenAI 兼容（DeepSeek / Ollama 等）与 Anthropic（Claude）两种接口格式；截图翻译 + 划词翻译；自动关闭模型思考模式保证响应速度 | - |
| **划词翻译** | 选中任意文字后弹出卡片，动作可切换：**翻译 / 解释 / 总结 / 改写**；支持语言切换（自动记忆上次目标语言）、拖拽调整卡片大小、一键复制 | `Ctrl+T`（默认，设置 → 通用 可改键） |
| **贴图 OCR / 翻译** | 贴图右键「识别文字 / 翻译」：识别钉在屏幕上的图片文字，文本/译文直接进剪贴板并气泡提示 | 贴图右键菜单 |
| **领域与术语表** | 设置中自定义翻译领域与专有名词翻译对，自动注入翻译提示词 | - |
| **窗口智能识别** | 自动识别鼠标下的窗口/控件级矩形（输入框、按钮、局部面板），辅助精确框选 | 截图时自动 |
| **活动监控**（可选） | 键入记录 + 窗口活跃时间线 + 中文上屏 OCR 快照，按天存本地 JSONL（`%LOCALAPPDATA%\GoodyBox\GoodyBox\monitor\`），供 GAH 管家生成「本日工作记录」。密码框自动打码（记 ● 占位）；中文输入经本地 OCR 识别上屏文字、截图即用即删；日志按保留期自动清理 | 设置 → 活动监控（默认关闭） |
| **GAH 智能体管家**（自研 always-on） | GoodyBox 自研 harness（Node/TS 侧车，家目录 `%LOCALAPPDATA%\GoodyBox\gah`）：**七栏目网页**（侧边栏三分区——工作区：对话 / 收件箱 / 自动化任务 / 上下文管理，扩展：技能 / MCP，设置：智能体设置）浏览器访问，设置页「打开」或 `Ctrl+G`；**事件驱动**——手动指令卡（`Ctrl+Alt+G`）派活、收件表 60s 排空、`schedule_wake` 定时唤醒（durable 重启不丢）；**29 件 `goodybox_*` 域工具**（经 `goodybox-cli.exe` shell 直调）越界唯一通道；工作区围栏 + 审批白名单 + 提示词禁令三重边界；**记忆三级承载**（MEMORY.md 索引 / 主题文件 / 归档）+ token 压力制压缩；**定时任务**：内置两件套（归纳+待办合并每 2 小时 / 月报探查每晚，GoodyBox 定时器驱动 wake，间隔 CRON 网页可调）+ 用户自定义 CRON 任务；日/月工作摘要按约定路径落盘，供桌面日历展示 | `Ctrl+G` / `Ctrl+Alt+G` / 设置页 |
| **桌面日历** | 贴壁纸常驻月历（壁纸之上、桌面图标之下，照搬 DesktopCal 3.33 同路线：Win32 注入 DLL 子类化 Explorer + 共享内存位图）；主题底板色 × 透明度（四套配色：宣纸墨朱/松烟青瓷/黛夜鎏金/暮山紫，20%–100%）；农历/节气/节日/ISO 周数/今日高亮；**双击日期**开当日**代办卡片列表**（每条一张圆角卡：左缘 `::` 把手**拖拽换位排序**、标题行带时间/提醒胶囊；点标题 300ms 平滑展开**简介**（只读；点卡片右上 ✏ 回填底部输入区编辑，回车保存）；卡体横滑或点 × **滑走删除**——过 40% 项宽或快甩飞出、高度收零再删；系统开「减少动态」全部直达终态、键盘 ↑↓/空格/Delete 等价操作；输入区两行：标题（≤10 字，可拖入文本/文件）+「全天/定时」+ 只选时分的定时器，第二行简介固定 4 行块；标题/简介回车都确认、Shift+Enter 换行；勾选完成 / 单独改提前量）；**代办三色**：白=等待做、绿=做完了、红=超时了（往日未完成与今日过点未完成标红，往日可补记改）；带时间的代办到期前按提前量**弹置顶 Windows 提醒窗**（标记完成 / 稍后 10 分钟 / 关闭；全局默认提前量可设，单条可单独覆盖）；agent 经 goodybox-cli 直读代办（`goodybox_todo_list`）；增删改走提案裁决（`goodybox_todo_add/complete/delete/edit` 生成提案，桌面弹窗逐条裁决后生效；title ≤10 字 / desc 简介任意长度）；功能入口收编进设置页桌面日历页（内容搜索/选择日期/导出导入/调整位置和大小/隐藏清单与内容/启停）；Explorer 重启 2s 内自愈；右键、框选、图标拖动完全不受影响 | 设置 → 桌面日历 |
| **桌面收纳盒** | 文件夹门户式桌面面板：一盒绑定一个真实文件夹的桌面视图（贴壁纸层级，与桌面日历同一注入通道），条目实时同步、双击打开文件；格子布局行数随条目自动增高、超容量翻页，盒是视图不搬文件，多盒并存 | 设置 → 收纳盒（管理 / 显隐） |
| **截图历史** | 贴图张贴时自动存一份到本地截图库（`%LOCALAPPDATA%\GoodyBox\GoodyBox\captures\年-月\`），后台服务逐张本地 OCR 写 `.label.json` 侧车标注（文本 + 时间戳，零 token），供 GAH agent 经 goodybox-cli 工具检索解读；保留 30 天，启动时 + 每日自动清理过期 PNG | 自动（后台服务） |
| **全盘文件秒搜** | Everything 式本地文件名即时搜索：五卷快照秒载（$MFT 直读 + USN 增量实时更新），`path:` / `ext:` / `size:` 过滤语法，多词 AND 与 `*`/`?` 通配符；索引后台建立，重建期间用部分就绪的索引，兼容模式卷照样可搜 | `Ctrl+Q`（设置 → 通用 可改键） |
| **内置域接口（goodybox-cli）** | 内置能力以 29 件 `goodybox_*` 域工具按九个模块分域，AI 经 shell 直调 `goodybox-cli.exe` 单体调用（子命令即工具名，可带/不带 `goodybox_` 前缀，`--json` 传参，`goodybox-cli tools` 列出全部 schema）：日历（日程增删查与显示设置读写）、代办（清单增删改查与完成标记）、活动监控（日志读取与监控设置）、收纳盒（目录查询与内容增删）、翻译（术语注入文本翻译）、系统设置（系统信息与应用设置读写）、截图识别（截图历史检索）、全局搜索（全盘文件秒搜）、摘要（日/月报落盘、读取与检索）。原九个 stdio 模块 server（`goodybox_mcp_<模块>.exe`）已随 T-138 路线裁决退役；GAH 侧车 McpHub 仅管理用户自定义 MCP server | shell 直调（`goodybox-cli <tool> --json '...'`） |
| **自动更新** | 启动时静默自查 GitHub Release 新版本（仅发现新版才提示）；下载 `GoodyBox-Setup-*.exe` 静默安装并自动重启（Inno Setup），开发目录形态只提示跳转下载页；仓库私有时在 设置 → 通用「GitHub 更新令牌」填对本仓库只读的 Fine-grained token（留空 = 匿名访问，公开仓无需配置） | 启动自动 / 关于对话框手动检查 |
| **待办云同步**（可选，默认关） | 桌面待办与自建云端双向同步：启动拉取一次、本地变更约 3 秒防抖推送、服务端有变更**长轮询秒级唤醒**对账（另配 5 分钟兜底），离线静默重试；条目级 LWW + 游标增量 + 删除墓碑，首登录以服务端为准收编本地；ai 条目不出桌面。设置 → 同步页：开关/服务器地址/CA 证书留页，登录·注册·修改密码三弹窗 + 已登录账号卡（token 只存本机 ini，密码不落盘）。需自建 [goodybox-sync-server](https://github.com/cyling250/goodybox-sync-server)（Java 版，协议见其 `docs/protocol.md`），服务端未部署时功能静默待命 | 设置 → 同步 |
| **系统托盘常驻** | 后台运行，托盘菜单（设置 / 关于 / 退出），开机自启可选 | - |

## 快速开始

```powershell
# 构建并运行（构建前先退出常驻的 GoodyBox；勿加 --parallel，原因见「构建」段警示）
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
build/Release/GoodyBox.exe

# 运行测试（可选）
ctest -C Release --test-dir build --output-on-failure
```

> 生成器按本机 VS 版本选择：VS 2026 用 `"Visual Studio 18 2026"`，VS 2022 用 `"Visual Studio 17 2022"`。
> 首次运行前需获取 Qt 套件、OCR 引擎与 zxing 二维码库（默认应装），见下方「外部依赖获取」；智能体功能另需系统安装 Node.js（≥ 24）并在 `gah/` 执行 `npm install`，见下方「构建」。

## 技术栈

| 组件 | 说明 |
|---|---|
| 语言 | C++17 |
| GUI | Qt 6.8.3 LTS（LGPL v3 动态链接，本地套件 `tools/qt`） |
| 构建 | CMake + MSVC（Visual Studio 2022/2026） |
| Node.js（≥ 24） | GAH 智能体侧车运行时（系统 PATH 提供；智能体功能需要，未装时其余功能不受影响） |
| OCR | RapidOCR（RapidOCR-json.exe 子进程管道模式，onnxruntime 本地离线，静态单文件引擎） |
| 翻译 | 大模型 API：OpenAI 兼容 `/chat/completions`（默认）与 Anthropic `/v1/messages` 双协议（DeepSeek / Ollama / Claude 等） |
| 窗口/控件识别 | Win32 窗口枚举 + Windows UI Automation（系统组件，无第三方依赖） |
| 热键 | Windows `RegisterHotKey`（user32） |

## 目录结构

```
├── CMakeLists.txt              # 根构建：配置 + 组装 GoodyBox.exe / goodybox-cli.exe / GoodyBoxCalendarHook.dll
├── src/
│   ├── main.cpp                # 程序入口
│   ├── app/                    # 应用外壳（组合根）：托盘 + 服务装配 + 功能模块
│   │   ├── CaptureHistoryJob.* #   截图历史后台服务（OCR 标注 + 30 天清理）
│   │   └── modules/            #   功能模块（截图/贴图/划词翻译/活动监控/GAH 宿主/收件表/发件箱/日历/收纳盒/全盘秒搜/云同步，可拔插）
│   ├── core/                   # 核心域（静态库 goodybox_core）
│   │   ├── annotation/         #   标注模型 + 渲染（AnnotationCanvas/Painter）
│   │   ├── agentharness/       #   agent 收发件纯函数域（收件表文档/退避死信/发件节流/wake 构造，可单测）
│   │   ├── box/                #   收纳盒域：盒定义仓库（BoxCatalog）+ 格子布局 + 图标服务
│   │   ├── calendar/           #   桌面日历域：农历/节气/节日 + 布局命中 + 任务与设置存储
│   │   ├── capture/            #   多屏捕获 + DPI 映射 + 窗口检测
│   │   ├── hotkey/             #   全局热键（GlobalHotKey）
│   │   ├── monitor/            #   活动监控域：键盘钩子/文本镜像/前台跟踪/OCR 快照管线/JSONL 存储
│   │   ├── ocr/                #   OCR 服务（RapidOCR-json 子进程调用）
│   │   ├── paths/              #   数据目录单一出口（dataRoot/monitor/captures/digest/calendar/box/gahHome/agentData/sync 等）
│   │   ├── search/             #   全盘秒搜域：FileIndex 索引 + SearchQuery 解析匹配 + USN 增量 + 引擎
│   │   ├── settings/           #   设置持久化（INI）
│   │   ├── sync/               #   待办云同步域：协议映射/状态（镜像+pending+游标）/diff-合并纯逻辑，可单测
│   │   ├── translation/        #   翻译服务 + 划词翻译
│   │   └── update/             #   自动更新：GitHub Release 检查 + 安装包下载静默安装
│   ├── ui/                     # 界面层（按功能分库，聚合为 goodybox_ui）
│   │   ├── box/                #   收纳盒面板 / 管理对话框 / 调整覆盖层
│   │   ├── calendar/           #   桌面日历：渲染器/共享画布/宿主控制器/代办面板/提醒弹窗
│   │   ├── capture/            #   截图画布 + 标注工具栏 + OCR 面板
│   │   ├── agent/              #   GAH 手动指令卡（Ctrl+Alt+G 全局小卡）
│   │   ├── pin/                #   贴图窗口
│   │   ├── search/             #   全盘秒搜迷你框（Spotlight 弹出窗口）
│   │   ├── settings/           #   设置对话框（左侧导航 + 分页）
│   │   ├── shared/             #   桌面表面共享底座（贴壁纸面板宿主/共享画布/壁纸提供者）
│   │   ├── theming/            #   FluentTheme：全 UI 配色唯一来源（四方向×明暗八套 token + QSS）
│   │   └── translate/          #   划词翻译卡片
│   ├── hook/                   # 桌面日历 Explorer 注入 DLL（纯 Win32，构建为 GoodyBoxCalendarHook.dll）
│   ├── mcpserver/              # 内置域接口逻辑源：goodybox-cli.exe 薄入口 cli_main.cpp + McpModules 模块目录 + McpToolsDomain 29 件 goodybox_* 域工具注册表，按模块分组（日历/代办/活动监控/收纳盒/翻译/系统设置/截图识别/全局搜索/摘要；九模块 stdio exe 已随 T-138 退役，GUI 侧核心面另留截图两件）
│   └── resources/              # 资源（qrc / 图标 / 日历皮肤贴图）
├── tests/                      # 域逻辑单元测试（QtTest，ctest 运行）
├── gah/                        # GAH 智能体管家侧车（Node/TS，always-on）
│   ├── src/                    #   provider / loop / gateway / mcp / session / tools / schedule / memory / approval / prompt 等域（mcp/ 内 McpHub 仅管用户自定义 MCP server；内置域接口走 goodybox-cli 直调）
│   ├── web/                    #   管家网页（单文件 index.html：工作区/扩展/设置三分区侧边栏）
│   └── test/                   #   vitest 单测
├── scripts/                    # 辅助脚本（纳管）：Qt/RapidOCR/zxing/WebView2 套件获取、ico 生成、性能基线
├── temp_scripts/               # 临时脚本与中间产物（不入库）
├── tools/                      # 第三方二进制（不入库，由脚本获取）
│   ├── qt/6.8.3/msvc2022_64/   #   Qt 套件
│   ├── rapidocr/               #   OCR 引擎（RapidOCR-json.exe + onnx 模型）
│   └── zxing/                  #   二维码识别库（zxing-cpp 源码）
├── packaging/                  # 安装脚本
│   └── GoodyBox.iss
└── build/                      # 构建输出（CMake 生成，忽略）
```

## 外部依赖获取

项目不依赖全局安装的 SDK，Qt / OCR 均为**免安装绿色套件**，由脚本一键下载到项目内。

### 1. Qt 6.8.3 → `tools/qt`

```powershell
python scripts/install_qt.py
```

如网络环境需要代理，可修改脚本内的代理常量。仅下载 `qtbase` / `qtsvg` / `qttools` 模块。构建后 `windeployqt` 自动部署 DLL 到 exe 旁。

### 2. RapidOCR → `tools/rapidocr`

```powershell
python scripts/install_rapidocr.py
```

下载 RapidOCR-json（onnxruntime 静态单文件引擎 + 中/英 onnx 模型，解包约 53MB；服务启动固定简中配置，cht/japan/korean/cyrillic 四套未使用的多语言 rec 模型由脚本自动裁剪），运行时由 RapidOcrService 通过 QProcess 子进程管道模式调用（协议与原 PaddleOCR-json 同构）。`scripts/install_paddleocr.py` 为旧引擎遗留脚本（PaddleOCR-json，297MB），保留备查，新部署勿用。

### 3. zxing-cpp → `tools/zxing`（可选但默认应装，二维码识别）

```powershell
python scripts/install_zxing.py
```

下载 zxing-cpp v2.2.1 源码（Apache-2.0，约 1.3MB）由 CMake 静态编入。不装时构建不报错，但配置期仅有一行提示、容易漏看——二维码识别功能将编译为不可用（截图工具栏「码」按钮提示组件未安装），因此默认应装。

## 构建

```powershell
# 前置：安装依赖（zxing 为可选但默认应装，不装则二维码识别功能不可用）
python scripts/install_qt.py
python scripts/install_rapidocr.py
python scripts/install_zxing.py

# 智能体功能需要：安装 GAH 侧车依赖（dependencies：MCP SDK；devDependencies：TypeScript / vitest / @types/node）
# 不使用智能体功能可跳过
cd gah
npm install
cd ..

# 配置（VS 2026；VS 2022 用 "Visual Studio 17 2022"）
cmake -S . -B build -G "Visual Studio 18 2026" -A x64

# 构建 Release（勿加 --parallel；构建前先退出常驻的 GoodyBox，见下方警示）
cmake --build build --config Release

# 运行
build/Release/GoodyBox.exe
```

> **禁止 `cmake --build` 加 `--parallel`**：GoodyBox 与 goodybox-cli.exe 的构建收尾命令（windeployqt 部署与 D3D 组件剔除）共用同一输出目录，并发会争抢文件。
> **构建前须先让常驻的 GoodyBox 优雅退出**（托盘菜单「退出」，或 `build/Release/GoodyBox.exe --quit`）：exe 文件锁会导致链接失败，勿用 taskkill 强杀。日常验证可用旁路构建目录（已 gitignore，如 `cmake -S . -B build-check ...`），不干扰生产实例。
> 环境变量 `QT_ROOT` 或 CMake 参数 `-DQT_ROOT=...` 可覆盖 Qt 套件路径。
> 若 `tools/rapidocr` 不存在，构建跳过 OCR 引擎拷贝，不阻断构建（运行时 OCR 提示不可用）。
> 若 `tools/zxing` 不存在，构建不报错（配置期仅一行提示，容易漏看），二维码识别功能编译为不可用。

打包发版：ISCC 前先跑 `python scripts/pack_gah_runtime.py` 铺入 gah 侧车（随包分发步骤，`--dry-run` 可预览；详见脚本 `--help`）。

## 使用指南

### 截图（F1）

1. 按 `F1` 进入截图模式，拖拽框选区域
2. 松开鼠标进入**编辑态**，选区高亮，底部弹出标注工具栏
3. 工具栏支持：
   - **形状**：矩形 / 椭圆 / 直线 / 箭头
   - **画笔**：铅笔 / 涂鸦笔 / 马赛克 / 橡皮擦
   - **文字**：在选区中添加文字标注
   - **属性**：线宽 / 填充 / 16 色颜色板
   - **操作**：撤销（`Ctrl+Z`）/ 重做（`Ctrl+Y`）/ 保存 / 复制 / 完成
4. `Enter` / 双击选区 / 点击"完成" → 确认截图（复制到剪贴板）
5. `Esc` 退出截图：没有标注时直接退出；已有标注时首次按 `Esc` 会在工具栏上方出现「再按一次 ESC 退出」轻提示（1 秒自动消失，按其他键或点击鼠标即继续编辑），再按一次 `Esc` 才退出，防止误触丢失标注

### OCR 文字识别

在截图编辑态中：
- **扫描按钮**：识别选区文字，以文本框覆盖到画布
- **【译】按钮**：识别文字并打开文字栏面板，可手动翻译

### 翻译

- **截图翻译**：文字栏面板中选择源/目标语言，点击「翻译」按钮；结果下方可一键复制
- **划词翻译**（默认 `Ctrl+T`，可在设置 → 通用改键）：选中任意文字后，弹出翻译卡片，选择语言后点击「翻译」；卡片支持拖拽调整大小（拖边缘，调整后不再随内容变化），译文过长可在文本区内滚动查看，结果右下方可一键复制
- **目标语言记忆**：在划词卡片或文字栏切换目标语言后自动记住，下次翻译直接使用，不再回到默认中文；源语言不做记忆，每次均由模型自动检测
- **领域与术语表**：设置 →「翻译领域与术语」中可填写翻译领域（逗号分隔）与专有名词翻译对（每行 `原文=译文`），翻译时注入系统提示词，让模型按领域惯例与指定译名输出
- **接口格式**：支持 OpenAI 兼容（`/chat/completions` + Bearer，默认）与 Anthropic（`/v1/messages` + `x-api-key`）两种协议，在 GAH 管家网页「智能体设置」切换；Anthropic 格式 Base URL 需填对应端点（DeepSeek：`https://api.deepseek.com/anthropic`，官方 Claude：`https://api.anthropic.com`）
- 翻译请求会显式关闭模型思考模式（`thinking` 参数，DeepSeek 两种格式均已实测生效；端点不支持时自动降级重发），并对混入正文的 `<think>` 思维链做兜底清洗，保证结果直出
- 翻译使用 OpenAI 兼容 API，Base URL / API Key / Model 在 GAH 管家网页「智能体设置」配置（翻译与划词同源）

### 贴图（F3）

将截图钉到屏幕上，始终置顶显示：
- **拖动**：按住鼠标左键移动位置
- **滚轮缩放**：0.2x ~ 5x
- **双击**：关闭贴图
- **右键菜单**：识别文字 / 翻译（文本/译文进剪贴板 + 气泡提示）/ 清除（仅屏幕）/ 销毁（同时删除文件）
- 贴图自动保存到 `exe目录/tempGoodyBox/`

### 窗口智能识别

截图时自动识别鼠标下方的矩形区域并预高亮，从窗口级细化到**控件级**：输入框、按钮、卡片、列表项等页面内元素均可直接点选。识别基于系统窗口枚举 + Windows UI Automation，不依赖图像分析，不会误选文字笔画闭合区域（如字母 o/e 的内圈）；对不支持 UIA 的程序自动退回窗口级矩形。按住拖动可随时改为手动框选。

## 设置

托盘右键 → 设置：左侧导航分页（**通用 / GAH智能体 / 桌面日历 / 收纳盒 / 截图 / 翻译 / 全盘秒搜 / 活动监控 / 同步**），跟随系统明暗主题。

> 模型 API 的**测试连接**按钮在 GAH 管家网页「智能体设置」页：发一次真实翻译请求验证连通性 / 鉴权 / 模型名，结果就地显示。

| 页 | 配置项 | 说明 | 默认值 |
|---|---|---|---|
| 通用 | 开机启动 | 登录时自动运行 | 关闭 |
| 通用 | GitHub 更新令牌 | 仓库私有时检查更新与安装包下载的凭据入口：GitHub Fine-grained token（对本仓库只读，Contents: Read-only）；写完即生效，仓库公开可留空 | 空（匿名） |
| 收纳盒 | 收纳盒管理 / 显示收纳盒 | 新建空盒、绑定文件夹、调整位置和列数；一键显隐全部收纳盒 | 显示开启 |
| 通用 | 全局快捷键 · 恢复默认键位 | 截图 / 贴图 / 划词翻译 / 唤起智能体网页 / 全盘秒搜 五键录入式改键，即时生效；冲突拒绝并回滚；可一键还原默认 | F1 · F3 · Ctrl+T · Ctrl+G · Ctrl+Q |
| 截图 | 贴图默认保存文件夹 | 贴图自动保存路径；留空 = 不自动保存 | `exe目录/tempGoodyBox/` |
| 翻译 | 模型 API | 接口格式 / Base URL / API Key / 模型在 GAH 管家网页「智能体设置」配置，翻译与划词同源（见下方 GAH智能体页行） | - |
| 翻译 | 领域与术语表 | 自定义领域（逗号分隔）与专有名词翻译对（`原文=译文` 每行一条） | 空 |
| 活动监控 | 开启活动监控 | 本地记录键入文字与窗口使用，供 GAH 管家生成「本日工作记录」；数据只存本机 | 关闭 |
| 活动监控 | 中文上屏 OCR 快照 | 检测到中文上屏时截取前台窗口做本地 OCR，识别后立即删除截图 | 开启 |
| 活动监控 | 判定离开的空闲时长 | 键鼠无输入超过该时长即判定离开，工作时长不再累计（10–3600 秒） | 120 秒 |
| 活动监控 | 日志保留天数 | 活动日志按天存放，超期目录启动时自动删除（1–3650 天） | 14 天 |
| 全盘秒搜 | 索引状态 / 重建索引 / 索引快照目录 | 索引进度与各卷文件数；重建后台进行，期间用部分就绪的索引；快照目录可打开清理 | - |
| GAH智能体 | 对话入口 | 打开 GAH 管家网页（Ctrl+G / 按钮，默认浏览器）；GAH 随 GoodyBox 常驻（可关） | 开 |
| GAH智能体 | 模型 API | 在 GAH 管家网页「智能体设置」配置（config.json 唯一真源，翻译与划词同源；本页留网页直达入口） | - |
| 桌面日历 | 显示农历/节气/节日 · 周数 · 日程内容 | 日历格附加信息显示开关 | 开启 |
| 通用 / 桌面日历 | 主题配色（通用页） / 底板不透明度 / 字体大小 | 四套配色（宣纸墨朱/松烟青瓷/黛夜鎏金/暮山紫）即时生效；底板不透明度 20%–100%（100% 实底，越低越透出桌面壁纸）；字体缩放 70%–160%（步进 5%） | 宣纸墨朱 / 100% / 100% |
| 桌面日历 | 默认提前提醒 | 带时间的代办到期前提前几分钟弹窗提醒（0 = 不提醒；单条代办可在面板里单独覆盖） | 15 分钟 |
| 桌面日历 | 启用桌面日历 / 显示日历清单 | 停用即整体撤下日历（壁纸注入暂停）；清单开关只隐藏清单、日历继续显示 | 开启 |
| 桌面日历 | 功能入口 | 内容搜索 / 选择日期 / 导出导入日程 / 调整位置和大小（全屏调整模式） | - |
| 同步 | 开启待办云同步 / 服务器地址 / CA 证书 | 需自建 goodybox-sync-server；登录/注册/状态行/立即同步同页（token 只存本机 ini，密码不落盘） | 关闭 |

> 应用设置持久化到 `exe目录/GoodyBox.ini`，便于查看与备份，纯本地不联网。
> 翻译 API 可换成任意 OpenAI 兼容服务，如 Ollama 本地：`http://localhost:11434/v1`

## 项目架构

采用**分层 + 功能模块化**架构：core 与 ui 各为静态库（ui 内按功能分库），app 可执行承载组合根与功能模块，模块间通过 `goodybox` 命名空间解耦。截图 / 贴图 / 划词翻译 / 活动监控 / GAH 宿主 / agent 收件表 / agent 发件箱 / 桌面日历 / 收纳盒 / 全盘秒搜是自包含的功能模块（`src/app/modules/`）：热键与窗口由各模块自管（截图 / 贴图 / 划词翻译 / GAH / 手动指令卡 / 全盘秒搜注册热键），托盘菜单由组合根收口（仅设置 / 关于 / 退出），桌面日历与收纳盒经共享的桌面表面宿主贴壁纸注入；**拔插一个功能 = 组合根删一处 `add()` + CMake 删一个目标**，后续新增小工具即照此模式接入。数据目录一律经 `core/paths/Paths` 单一出口取根（主程序与 goodybox-cli 同口径，禁各模块自拼）；GAH 宿主模块（`GahModule`）负责侧车拉起/看门狗/stdout token 捕获/摘要落盘监听；两件套定时任务由 GoodyBox 定时器驱动（判定纯函数在 `core/agentharness`，可单测），prompt 模板唯一归属 `agentharness::builtinTaskText`。进程拓扑四件：`GoodyBox.exe` 主程序（常驻托盘）+ `goodybox-cli.exe`（域工具 shell 直调，调起即退）+ `GoodyBoxCalendarHook.dll`（桌面日历 Explorer 注入）+ gah 侧车（Node 常驻）。

```
app/         应用层（可执行入口）
  ├─ MainWindow  组合根：托盘（设置/关于/退出）+ 服务装配 + 模块注册
  └─ modules     功能模块（capture / pin / selectionTranslate / activitymonitor /
                 gah / agentInbox / agentOutbox / calendar / box / search，可拔插）
core/        核心域（静态库，与 UI 解耦）
  ├─ annotation   标注模型与渲染
  ├─ box          收纳盒域：盒定义仓库 / 格子布局 / 图标服务
  ├─ calendar     桌面日历域：农历/节气/节日 + 任务与设置存储
  ├─ capture      多屏捕获与窗口检测
  ├─ hotkey       全局热键
  ├─ monitor      活动监控域：键盘钩子/文本镜像/OCR 快照管线/JSONL 存储
  ├─ ocr          OCR 服务
  ├─ paths        数据目录单一出口（dataRoot/monitor/captures/digest/calendar/box/gahHome/agentData 等）
  ├─ search       全盘秒搜域：FileIndex 索引 / SearchQuery 解析匹配 / USN 增量 / SearchEngine 引擎
  ├─ settings     设置持久化
  ├─ translation  翻译与划词翻译
  └─ update       自动更新：Release 检查 + 安装包下载静默安装
ui/          界面层（静态库，依赖 core）
  ├─ box          收纳盒面板 / 管理对话框 / 调整覆盖层
  ├─ calendar     桌面日历：渲染器 / 日历面板 / 代办面板 / 提醒弹窗 / 搜索表单
  ├─ capture      截图窗口 + 工具栏 + OCR 面板
  ├─ agent        GAH 手动指令卡（Ctrl+Alt+G 全局小卡）
  ├─ pin          贴图窗口
  ├─ search       全盘秒搜迷你框（Spotlight 弹出窗口）
  ├─ settings     设置对话框
  ├─ shared       桌面表面共享底座（贴壁纸面板宿主/共享画布）
  ├─ theming      FluentTheme：全 UI 配色唯一来源
  └─ translate    划词翻译卡片
mcpserver/   内置域接口逻辑源（goodybox-cli.exe 单体——29 件 goodybox_* 域工具按九模块分域，AI 经 shell 直调；原九个 stdio 模块 server 已随 T-138 退役）
             日历三件旧名（calendar_task_add/delete/tasks_get）保留兼容入参，但已不收独立实现：读写与 todo_* 共用同一条管线（applyTodoProposal 写盘、locateTodo 定位、collectTodosByDay 收集）
```

## 相关仓库

- [goodybox-sync-server](https://github.com/cyling250/goodybox-sync-server)——待办云同步服务端（Java 21 / Spring Boot 3）
- [goodybox-mobile](https://github.com/cyling250/goodybox-mobile)——待办云同步 Android 移动端（Kotlin / Compose）

## License

本项目采用 [GNU General Public License v3.0（GPL-3.0）](LICENSE)授权：任何二次开发、分发的衍生作品都必须以 GPL-3.0 开源，闭源商用不被允许。

Qt 按 LGPL v3 动态链接使用（Qt 自身许可证不变）。
