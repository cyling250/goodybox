# GoodyBox

> Windows 全局实用小工具箱：截图、贴图、离线 OCR、大模型翻译、活动监控、桌面日历与代办提醒、收纳盒、全盘文件秒搜，更多小工具持续加入

[![License](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C)
![Qt 6.8](https://img.shields.io/badge/Qt-6.8.3-41CD52)
![OCR](https://img.shields.io/badge/OCR-RapidOCR%20onnx-5C3EE8)

GoodyBox 是一个常驻系统托盘的 Windows 智能管家工具箱——热键一按，工具就「Pop」地弹出来，AI 管家随叫随到。当前内置**全场景截图、贴图、本地离线 OCR 文字识别与大模型翻译、活动监控、dsh 后台服务（DeepSeek 桌面端编排 + MCP 工具）、桌面日历与代办提醒、桌面收纳盒、截图历史、全盘文件秒搜**，持续新增小工具。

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
| **划词翻译** | 选中任意文字后弹出卡片，动作可切换：**翻译 / 解释 / 总结 / 改写**；支持语言切换（自动记忆上次目标语言）、拖拽调整卡片大小、一键复制 | `Ctrl+T`（默认，设置 → 快捷键 可改键） |
| **贴图 OCR / 翻译** | 贴图右键「识别文字 / 翻译」：识别钉在屏幕上的图片文字，文本/译文直接进剪贴板并气泡提示 | 贴图右键菜单 |
| **领域与术语表** | 设置中自定义翻译领域与专有名词翻译对，自动注入翻译提示词 | - |
| **窗口智能识别** | 自动识别鼠标下的窗口/控件级矩形（输入框、按钮、局部面板），辅助精确框选 | 截图时自动 |
| **活动监控**（可选） | 键入记录 + 窗口活跃时间线 + 中文上屏 OCR 快照，按天存本地 JSONL（`%LOCALAPPDATA%\GoodyBox\monitor\`），供 DeepSeek Harness 生成「本日工作记录」。密码框自动打码（记 ● 占位）；中文输入经本地 OCR 识别上屏文字、截图即用即删；日志按保留期自动清理 | 设置 → 活动监控（默认关闭） |
| **DeepSeek Harness（dsh）** | 主界面为官方 dsh 桌面端（独立 Electron 应用，自带 host/更新/账号），GoodyBox 退为后台服务：`Ctrl+G` 热键 / 设置页按钮一键启动或前置桌面端；**未安装时唤起安装向导**——从官方源 `download.deepseek.com` 取版本、下载（进度/断点续传/SHA-512 校验）后静默安装并自动启动，全程免确认；init 自动完成桌面端集成装配（MCP 工具 patch 幂等写入桌面端 profile、人格基线迁移、旧数据迁移）；**桌面端保活**（默认开）：GoodyBox 启动后台拉起桌面端 + 每分钟断活自动补回；**三条托管自动化任务**：记录归纳（每小时，键盘/活动增量更新本日记录）、月报探查（每天 4:00 补收当月月报缺漏、只记本日之前）、待办自动管理（每小时从活动与记录推断待办线索自动增删改查，设置页可关）；日/月工作摘要按约定路径落盘，供桌面日历展示 | `Ctrl+G` / 设置页 |
| **桌面日历** | 贴壁纸常驻月历（壁纸之上、桌面图标之下，照搬 DesktopCal 3.33 同路线：Win32 注入 DLL 子类化 Explorer + 共享内存位图）；主题底板色 × 透明度（四套配色：墨玉/松烟/云白/暖沙，20%–100%）；农历/节气/节日/ISO 周数/今日高亮；**双击日期**开当日**代办卡片列表**（每条一张圆角卡：左缘 `::` 把手**拖拽换位排序**、标题行带时间/提醒胶囊；点标题 300ms 平滑展开**简介**（只读；点卡片右上 ✏ 回填底部输入区编辑，回车保存）；卡体横滑或点 × **滑走删除**——过 40% 项宽或快甩飞出、高度收零再删；系统开「减少动态」全部直达终态、键盘 ↑↓/空格/Delete 等价操作；输入区两行：标题（≤10 字，可拖入文本/文件）+「全天/定时」+ 只选时分的定时器，第二行简介固定 4 行块；标题/简介回车都确认、Shift+Enter 换行；勾选完成 / 单独改提前量）；**代办三色**：白=等待做、绿=做完了、红=超时了（往日未完成与今日过点未完成标红，往日可补记改）；带时间的代办到期前按提前量**弹置顶 Windows 提醒窗**（标记完成 / 稍后 10 分钟 / 关闭；全局默认提前量可设，单条可单独覆盖）；AGENT 经 MCP `goodybox_todo_*` 五工具完整操作代办（title ≤10 字 / desc 简介任意长度）；功能入口收编进设置页桌面日历页（内容搜索/选择日期/导出导入/调整位置和大小/隐藏清单与内容/启停）；Explorer 重启 2s 内自愈；右键、框选、图标拖动完全不受影响 | 设置 → 桌面日历 |
| **桌面收纳盒** | 文件夹门户式桌面面板：一盒绑定一个真实文件夹的桌面视图（贴壁纸层级，与桌面日历同一注入通道），条目实时同步、双击打开文件；格子布局行数随条目自动增高、超容量翻页，盒是视图不搬文件，多盒并存 | 设置 → 通用（管理 / 显隐） |
| **截图历史** | 贴图张贴时自动存一份到本地截图库（`%LOCALAPPDATA%\GoodyBox\captures\年-月\`），后台服务逐张本地 OCR 写 `.label.json` 侧车标注（文本 + 时间戳，零 token），供 dsh agent 经 MCP 工具检索解读；保留 30 天，启动时 + 每日自动清理过期 PNG | 自动（后台服务） |
| **全盘文件秒搜** | Everything 式本地文件名即时搜索：五卷快照秒载（$MFT 直读 + USN 增量实时更新），`path:` / `ext:` / `size:` 过滤语法，多词 AND 与 `*`/`?` 通配符；索引后台建立，重建期间用部分就绪的索引，兼容模式卷照样可搜 | `Ctrl+Q`（设置 → 快捷键 可改键） |
| **MCP 服务器** | 独立进程 `goodybox_mcp_server`（MCP stdio），由 dsh 桌面端经 mcp-manager 拉起，把桌面能力以 31 件 `goodybox_*` 工具暴露给 agent：活动日志与监控设置读取、日/月报落盘与读取、日历任务与设置读写、代办增删改查完成、收纳盒目录与增删、截图历史检索、划词翻译、系统信息与系统设置读写、整屏截图、图片离线 OCR、全盘文件搜索 | 自动（dsh 拉起） |
| **自动更新** | 启动时静默自查 GitHub Release 新版本（仅发现新版才提示）；下载 `GoodyBox-Setup-*.exe` 静默安装并自动重启（Inno Setup），开发目录形态只提示跳转下载页 | 启动自动 / 关于对话框手动检查 |
| **系统托盘常驻** | 后台运行，托盘菜单（设置 / 关于 / 退出），开机自启可选 | - |

## 快速开始

```powershell
# 构建并运行
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
build/Release/GoodyBox.exe

# 运行测试（可选）
ctest -C Release --test-dir build --output-on-failure
```

> 生成器按本机 VS 版本选择：VS 2026 用 `"Visual Studio 18 2026"`（本机口径），VS 2022 用 `"Visual Studio 17 2022"`。
> 首次运行前需获取 Qt 套件与 OCR 引擎，见下方「外部依赖获取」。

## 技术栈

| 组件 | 说明 |
|---|---|
| 语言 | C++17 |
| GUI | Qt 6.8.3 LTS（LGPL v3 动态链接，本地套件 `tools/qt`） |
| 构建 | CMake + MSVC（Visual Studio 2022/2026） |
| OCR | RapidOCR（RapidOCR-json.exe 子进程管道模式，onnxruntime 本地离线，静态单文件引擎） |
| 翻译 | 大模型 API：OpenAI 兼容 `/chat/completions`（默认）与 Anthropic `/v1/messages` 双协议（DeepSeek / Ollama / Claude 等） |
| 窗口/控件识别 | Win32 窗口枚举 + Windows UI Automation（系统组件，无第三方依赖） |
| 热键 | Windows `RegisterHotKey`（user32） |

## 目录结构

```
├── CMakeLists.txt              # 根构建：配置 + 组装可执行与 MCP 服务器
├── src/
│   ├── main.cpp                # 程序入口
│   ├── app/                    # 应用外壳（组合根）：托盘 + 服务装配 + 功能模块
│   │   ├── CaptureHistoryJob.* #   截图历史后台服务（OCR 标注 + 30 天清理）
│   │   └── modules/            #   功能模块（截图/贴图/划词翻译/活动监控/dsh/日历/收纳盒/全盘秒搜，可拔插）
│   ├── core/                   # 核心域（静态库 goodybox_core）
│   │   ├── annotation/         #   标注模型 + 渲染（AnnotationCanvas/Painter）
│   │   ├── box/                #   收纳盒域：盒定义仓库（BoxCatalog）+ 格子布局 + 图标服务
│   │   ├── calendar/           #   桌面日历域：农历/节气/节日 + 布局命中 + 任务与设置存储
│   │   ├── capture/            #   多屏捕获 + DPI 映射 + 窗口检测
│   │   ├── hotkey/             #   全局热键（GlobalHotKey）
│   │   ├── monitor/            #   活动监控域：键盘钩子/文本镜像/前台跟踪/OCR 快照管线/JSONL 存储
│   │   ├── ocr/                #   OCR 服务（RapidOCR-json 子进程调用）
│   │   ├── paths/              #   数据目录单一出口（dataRoot/monitor/captures/digest/calendar/box/dshHome 等）
│   │   ├── search/             #   全盘秒搜域：FileIndex 索引 + SearchQuery 解析匹配 + USN 增量 + 引擎
│   │   ├── settings/           #   设置持久化（INI）
│   │   ├── translation/        #   翻译服务 + 划词翻译
│   │   └── update/             #   自动更新：GitHub Release 检查 + 安装包下载静默安装
│   ├── ui/                     # 界面层（按功能分库，聚合为 goodybox_ui）
│   │   ├── box/                #   收纳盒面板 / 管理对话框 / 调整覆盖层
│   │   ├── calendar/           #   桌面日历：渲染器/共享画布/宿主控制器/代办面板/提醒弹窗
│   │   ├── capture/            #   截图画布 + 标注工具栏 + OCR 面板
│   │   ├── dsh/                #   DeepSeek Harness 安装向导（唤起官方桌面端）
│   │   ├── pin/                #   贴图窗口
│   │   ├── search/             #   全盘秒搜迷你框（Spotlight 弹出窗口）
│   │   ├── settings/           #   设置对话框（左侧导航 + 分页）
│   │   ├── shared/             #   桌面表面共享底座（贴壁纸面板宿主/共享画布/壁纸提供者）
│   │   ├── theming/            #   FluentTheme：全 UI 配色唯一来源（明暗双套 token + QSS）
│   │   └── translate/          #   划词翻译卡片
│   ├── hook/                   # 桌面日历 Explorer 注入 DLL（纯 Win32，构建为 GoodyBoxCalendarHook.dll）
│   ├── mcpserver/              # goodybox_mcp_server：MCP stdio 能力桥（31 件 goodybox_* 工具：活动/日报月报/日历与代办/收纳盒/截图历史/翻译/系统设置/秒搜/截图/OCR）
│   └── resources/              # 资源（qrc / 图标 / 日历皮肤贴图）
├── tests/                      # 域逻辑单元测试（QtTest，ctest 运行）
├── scripts/                    # 辅助脚本（纳管）：Qt/RapidOCR/zxing/dsh/WebView2 套件获取、dsh 运行时打包、ico 生成、性能基线
├── temp_scripts/               # 临时脚本与中间产物（不推送）
├── tools/                      # 第三方二进制（不推送，由脚本生成）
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

经 `127.0.0.1:17890` 代理访问 Qt 官方仓库（脚本内常量，按本机实际代理端口调整），仅下载 `qtbase` / `qtsvg` / `qttools` 模块。构建后 `windeployqt` 自动部署 DLL 到 exe 旁。

### 2. RapidOCR → `tools/rapidocr`

```powershell
python scripts/install_rapidocr.py
```

下载 RapidOCR-json（onnxruntime 静态单文件引擎 + 中/英 onnx 模型，解包约 55MB；服务启动固定简中配置，cht/japan/korean/cyrillic 四套未使用的多语言 rec 模型由脚本自动裁剪），运行时由 RapidOcrService 通过 QProcess 子进程管道模式调用（协议与原 PaddleOCR-json 同构）。`scripts/install_paddleocr.py` 为旧引擎遗留脚本（PaddleOCR-json，297MB），保留备查，新部署勿用。

### 3. zxing-cpp → `tools/zxing`（可选，二维码识别）

```powershell
python scripts/install_zxing.py
```

下载 zxing-cpp v2.2.1 源码（Apache-2.0，约 1.3MB）由 CMake 静态编入。**缺失时构建不阻断**，仅二维码按钮提示组件未安装。

## 构建

```powershell
# 前置：安装依赖
python scripts/install_qt.py
python scripts/install_rapidocr.py

# 配置（VS 2026；VS 2022 用 "Visual Studio 17 2022"）
cmake -S . -B build -G "Visual Studio 18 2026" -A x64

# 构建 Release
cmake --build build --config Release

# 运行
build/Release/GoodyBox.exe
```

> 环境变量 `QT_ROOT` 或 CMake 参数 `-DQT_ROOT=...` 可覆盖 Qt 套件路径。
> 若 `tools/rapidocr` 不存在，构建跳过 OCR 引擎拷贝，不阻断构建（运行时 OCR 提示不可用）。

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
- **划词翻译**（默认 `Ctrl+T`，可在设置 → 快捷键改键）：选中任意文字后，弹出翻译卡片，选择语言后点击「翻译」；卡片支持拖拽调整大小（拖边缘，调整后不再随内容变化），译文过长可在文本区内滚动查看，结果右下方可一键复制
- **目标语言记忆**：在划词卡片或文字栏切换目标语言后自动记住，下次翻译直接使用，不再回到默认中文；源语言不做记忆，每次均由模型自动检测
- **领域与术语表**：设置 →「翻译领域与术语」中可填写翻译领域（逗号分隔）与专有名词翻译对（每行 `原文=译文`），翻译时注入系统提示词，让模型按领域惯例与指定译名输出
- **接口格式**：支持 OpenAI 兼容（`/chat/completions` + Bearer，默认）与 Anthropic（`/v1/messages` + `x-api-key`）两种协议，在设置 →「接口格式」切换；Anthropic 格式 Base URL 需填对应端点（DeepSeek：`https://api.deepseek.com/anthropic`，官方 Claude：`https://api.anthropic.com`）
- 翻译请求会显式关闭模型思考模式（`thinking` 参数，DeepSeek 两种格式均已实测生效；端点不支持时自动降级重发），并对混入正文的 `<think>` 思维链做兜底清洗，保证结果直出
- 翻译使用 OpenAI 兼容 API，在设置中配置 Base URL / API Key / Model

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

托盘右键 → 设置：左侧导航分页（**通用 / 快捷键 / 截图与贴图 / 翻译 / 活动监控 / DeepSeek Harness / 桌面日历**），跟随系统明暗主题。

> 「翻译」页提供**测试连接**按钮：用表单当前值（保存前也可）发一次真实翻译请求，成功/Key 无效/模型名错误均会给出中文原因；API Key 支持「显示」切换，便于核对粘贴内容。

| 页 | 配置项 | 说明 | 默认值 |
|---|---|---|---|
| 通用 | 开机启动 | 登录时自动运行 | 关闭 |
| 通用 | 收纳盒管理 / 显示收纳盒 | 新建空盒、绑定文件夹、调整位置和列数；一键显隐全部收纳盒 | 显示开启 |
| 快捷键 | 全局快捷键 · 恢复默认键位 | 截图 / 贴图 / 划词翻译 / 唤起桌面端 / 全盘秒搜 五键录入式改键，即时生效；冲突拒绝并回滚；可一键还原默认 | F1 · F3 · Ctrl+T · Ctrl+G · Ctrl+Q |
| 快捷键 | 全盘秒搜（索引状态 / 重建索引 / 索引快照目录） | 索引进度与各卷文件数；重建后台进行，期间用部分就绪的索引；快照目录可打开清理 | - |
| 截图与贴图 | 贴图默认保存文件夹 | 贴图自动保存路径；留空 = 不自动保存 | `exe目录/tempGoodyBox/` |
| 翻译 | 接口格式 | 翻译 API 协议：OpenAI 兼容 / Anthropic | OpenAI 兼容 |
| 翻译 | API Base URL | OpenAI 兼容端点；选 Anthropic 格式时填其端点（如 DeepSeek `https://api.deepseek.com/anthropic`、官方 `https://api.anthropic.com`） | `https://api.deepseek.com/v1` |
| 翻译 | API Key | 密钥（自行填入） | 空 |
| 翻译 | Model | 模型名 | `deepseek-v4-flash` |
| 翻译 | 领域与术语表 | 自定义领域（逗号分隔）与专有名词翻译对（`原文=译文` 每行一条） | 空 |
| 活动监控 | 开启活动监控 | 本地记录键入文字与窗口使用，供 DeepSeek Harness 生成「本日工作记录」；数据只存本机 | 关闭 |
| 活动监控 | 中文上屏 OCR 快照 | 检测到中文上屏时截取前台窗口做本地 OCR，识别后立即删除截图 | 开启 |
| 活动监控 | 判定离开的空闲时长 | 键鼠无输入超过该时长即判定离开，工作时长不再累计（10–3600 秒） | 120 秒 |
| 活动监控 | 日志保留天数 | 活动日志按天存放，超期目录启动时自动删除（1–3650 天） | 14 天 |
| DeepSeek Harness | 打开 DeepSeek Harness | 唤起官方 dsh 桌面端（Ctrl+G / 按钮）；未安装时自动从官方源下载静默安装（T-083 安装向导）；模型与权限在桌面端自身设置页配置 | - |
| DeepSeek Harness | 待办自动管理 | AI 每小时从活动与记录推断待办线索，自动增删改查桌面日历代办（关闭即移除管家里的对应定时任务；桌面上完成的/超时的代办显示绿色和红色） | 开 |
| DeepSeek Harness | 桌面端随 GoodyBox 常驻 | 启动时后台拉起 dsh 桌面端，每分钟检查一次、不在就自动拉回（定时任务只在桌面端运行时执行；关闭后需手动开桌面端） | 开 |
| 桌面日历 | 显示农历/节气/节日 · 周数 · 日程内容 | 日历格附加信息显示开关 | 开启 |
| 桌面日历 | 配色方案 / 底板不透明度 / 字体大小 | 四套配色（墨玉/松烟/云白/暖沙）即时生效；底板不透明度 20%–100%（100% 实底，越低越透出桌面壁纸）；字体缩放 70%–160%（步进 5%） | 墨玉 / 100% / 100% |
| 桌面日历 | 默认提前提醒 | 带时间的代办到期前提前几分钟弹窗提醒（0 = 不提醒；单条代办可在面板里单独覆盖） | 15 分钟 |
| 桌面日历 | 启用桌面日历 / 显示日历清单 | 停用即整体撤下日历（壁纸注入暂停）；清单开关只隐藏清单、日历继续显示 | 开启 |
| 桌面日历 | 功能入口 | 内容搜索 / 选择日期 / 导出导入日程 / 调整位置和大小（全屏调整模式） | - |

> 应用设置持久化到 `exe目录/GoodyBox.ini`，便于查看与备份，纯本地不联网。
> 翻译 API 可换成任意 OpenAI 兼容服务，如 Ollama 本地：`http://localhost:11434/v1`

## 项目架构

采用**分层 + 功能模块化**架构：core 与 ui 各为静态库（ui 内按功能分库），app 可执行承载组合根与功能模块，模块间通过 `goodybox` 命名空间解耦。截图 / 贴图 / 划词翻译 / 活动监控 / DeepSeek Harness / 桌面日历 / 收纳盒 / 全盘秒搜是自包含的功能模块（`src/app/modules/`）：热键与窗口由各模块自管（截图 / 贴图 / 划词翻译 / dsh / 全盘秒搜注册热键），托盘菜单由组合根收口（仅设置 / 关于 / 退出），桌面日历与收纳盒经共享的桌面表面宿主贴壁纸注入；**拔插一个功能 = 组合根删一处 `add()` + CMake 删一个目标**，后续新增小工具即照此模式接入。数据目录一律经 `core/paths/Paths` 单一出口取根（主程序与 MCP server 两进程同口径，禁各模块自拼）；dsh 模块的桌面集成预置（patch/人格/工作区/调度）自包含在 `modules/dsh/DshProvision`（模板唯一归属、预置 JSON 纯函数可单测），DshModule 本体只留唤起/摘要监听（悬浮球与心跳消费已退役）。

```
app/         应用层（可执行入口）
  ├─ MainWindow  组合根：托盘（设置/关于/退出）+ 服务装配 + 模块注册
  └─ modules     功能模块（capture / pin / selectionTranslate / activitymonitor /
                 dsh（含 dsh/DshProvision 集成预置）/ calendar / box / search，可拔插）
core/        核心域（静态库，与 UI 解耦）
  ├─ annotation   标注模型与渲染
  ├─ box          收纳盒域：盒定义仓库 / 格子布局 / 图标服务
  ├─ calendar     桌面日历域：农历/节气/节日 + 任务与设置存储
  ├─ capture      多屏捕获与窗口检测
  ├─ hotkey       全局热键
  ├─ monitor      活动监控域：键盘钩子/文本镜像/OCR 快照管线/JSONL 存储
  ├─ ocr          OCR 服务
  ├─ paths        数据目录单一出口（dataRoot/monitor/captures/digest/calendar/box/dshHome 等）
  ├─ search       全盘秒搜域：FileIndex 索引 / SearchQuery 解析匹配 / USN 增量 / SearchEngine 引擎
  ├─ settings     设置持久化
  ├─ translation  翻译与划词翻译
  └─ update       自动更新：Release 检查 + 安装包下载静默安装
ui/          界面层（静态库，依赖 core）
  ├─ box          收纳盒面板 / 管理对话框 / 调整覆盖层
  ├─ calendar     桌面日历：渲染器 / 日历面板 / 代办面板 / 提醒弹窗 / 搜索表单
  ├─ capture      截图窗口 + 工具栏 + OCR 面板
  ├─ dsh          DeepSeek Harness 安装向导
  ├─ pin          贴图窗口
  ├─ search       全盘秒搜迷你框（Spotlight 弹出窗口）
  ├─ settings     设置对话框
  ├─ shared       桌面表面共享底座（贴壁纸面板宿主/共享画布）
  ├─ theming      FluentTheme：全 UI 配色唯一来源
  └─ translate    划词翻译卡片
mcpserver/   MCP 能力桥（goodybox_mcp_server：31 件 goodybox_* 工具——活动/日报月报/日历与代办/收纳盒/截图历史/翻译/系统设置/秒搜/截图/OCR，dsh 桌面端经 stdio 拉起）
```

## License

本项目采用 [GNU General Public License v3.0（GPL-3.0）](LICENSE)授权：任何二次开发、分发的衍生作品都必须以 GPL-3.0 开源，闭源商用不被允许。

Qt 按 LGPL v3 动态链接使用（Qt 自身许可证不变）。
