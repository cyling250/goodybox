# 第三方组件与素材声明（THIRD-PARTY NOTICES）

GoodyBox 桌面端使用了以下第三方组件与素材。本文件集中声明其来源、许可与用途，
供分发与合规检查使用。各项均经源码注释与脚本核实（核实位置逐条标注）。

> 主项目 GoodyBox 采用 GPL-3.0 许可（见 `LICENSE`）。下列第三方组件依其自身许可
> 使用，本文件不改变各组件的许可条款。

---

## 1. zxing-cpp（二维码识别库）

- **版本**：v2.2.1
- **来源**：https://github.com/zxing-cpp/zxing-cpp （由 `scripts/install_zxing.py` 下载源码到 `tools/zxing/`）
- **许可**：Apache-2.0
- **使用方式**：CMake 静态编入（可选组件，默认应装；未安装时二维码识别功能编译为不可用）
- **用途**：截图选区内二维码识别（一图多码）
- **核实位置**：`README.md`「外部依赖获取」节（v2.2.1、Apache-2.0）

## 2. RapidOCR-json 引擎与 PP-OCR onnx 模型（本地离线 OCR）

- **引擎**：RapidOCR-json v0.2.0
- **引擎来源**：https://github.com/hiroi-sora/RapidOCR-json （GitHub Release，由 `scripts/install_rapidocr.py` 下载解包到 `tools/rapidocr/`）
- **引擎许可**：MIT（上游仓库 LICENSE，2026-12 核实；引擎基于 RapidOcrOnnx / onnxruntime）
- **模型**：PaddleOCR PP-OCR v3 / v4 det / cls / rec onnx 模型与配套字典（`tools/rapidocr/models/`）
- **模型来源**：PaddleOCR 官方模型（PaddlePaddle/PaddleOCR，随仓库以 Apache-2.0 发布），经 hiroi-sora 转换为 onnx 格式随 RapidOCR-json 分发
- **使用方式**：`RapidOcrService` 以 QProcess 子进程管道模式调用（常驻、按需回收；服务启动固定简中 v4 配置）
- **用途**：本地离线文字识别（截图 OCR、贴图 OCR、活动监控上屏 OCR、截图历史标注）
- **核实位置**：`src/core/ocr/RapidOcrService.h:80`（「基于 RapidOCR-json（onnxruntime，hiroi-sora）」）、`scripts/install_rapidocr.py` 头注释（版本、下载地址、模型布局）

## 3. Material Design 图标（托盘图标）

- **素材**：Material Design 相机图标（资源 `:/app_icon.svg`）
- **许可**：Apache-2.0（Google Material Icons，按 Apache-2.0 发布）
- **使用方式**：作为资源编入 qrc，托盘图标显示
- **用途**：系统托盘图标
- **核实位置**：`src/app/MainWindow.cpp:54`（「托盘（使用资源图标：Material Design 相机图标，Apache 2.0 许可）」）

## 4. 日历皮肤贴图（自有复刻来源，非第三方组件）

- **素材**：`src/resources/calendar/9GridEle*.png` 共 3 张（底板蓝渐变 / 周末棕渐变 / 今日高亮黄框，60×60 九宫格切片，合计约 3KB）
- **来源**：桌面日历自研复刻过程素材。桌面日历模块整体为本项目自有代码——从作者自有的
  rlqd 复刻工程（AI 辅助实现的 DesktopCal 3.33 行为复刻，**未反编译**）移植为 Qt；
  本三张贴图为该复刻过程所用（疑似 AI 生成，PNG 内无任何元数据/品牌信息，经查为
  纯渐变调色板切片）
- **合规结论**：代码与素材均为自有，无第三方许可义务。如需绝对稳妥，可用自绘等效
  素材替换（纯渐变 + 描边，重绘不影响外观），非分发前置条件

---

## 其它运行时依赖（不随源码再分发，仅运行时部署）

- **Qt 6.8.3 LTS**：LGPL v3，动态链接；安装包内的 Qt 运行库经 `windeployqt` 部署，
  LGPL v3 义务（含替换使用该 Qt 运行库的自由）由分发方保证。见 `README.md` 技术栈节。
- **onnxruntime**：MIT，静态链接于 RapidOCR-json.exe 内（随第 2 项一并分发），本仓不直接引用其源码。
