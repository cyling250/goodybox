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

## 4. 农历算法与数据（桌面日历）

- **来源**：照搬 rlqd 之 CalendarClone / `ChineseCalendar.cs`（.NET `ChineseLunisolarCalendar` 等价实现：1900–2100 压缩表 + 迭代换算）
- **许可**：**⚠ 上游 rlqd 许可待确认，确认前不得用于任何商用分发**
- **使用方式**：C++ 移植（`src/core/calendar/ChineseCalendar.{h,cpp}`），压缩表逐项一致；2020–2030 逐日真值校验通过
- **用途**：桌面日历的农历日/农历月/节气/节日标注
- **核实位置**：`src/core/calendar/ChineseCalendar.h:23`、`src/core/calendar/ChineseCalendar.cpp:9`
- **说明**：本项为必须先行解决合规问题的组件——在确认上游 rlqd 仓库许可之前，
  含此代码的分发物不得商用；确认后请更新本节并移除本警示。

---

## 其它运行时依赖（不随源码再分发，仅运行时部署）

- **Qt 6.8.3 LTS**：LGPL v3，动态链接；安装包内的 Qt 运行库经 `windeployqt` 部署，
  LGPL v3 义务（含替换使用该 Qt 运行库的自由）由分发方保证。见 `README.md` 技术栈节。
- **onnxruntime**：MIT，静态链接于 RapidOCR-json.exe 内（随第 2 项一并分发），本仓不直接引用其源码。
