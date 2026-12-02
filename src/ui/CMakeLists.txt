# ============================================================
# goodybox_ui：界面层——按功能拆分静态库，聚合为 goodybox_ui 接口目标。
#
# 功能边界在链接图中显式表达：
#   * 每个功能一个静态库，互不链接（截图 / 贴图 / 划词翻译 / 设置界面）；
#   * app 只链接聚合目标 goodybox_ui；
#   * 拔插功能 = 增删对应目标与聚合行 + 组合根增删一处模块注册。
# 共享依赖（goodybox_core）经 PUBLIC 传递，跨层包含路径统一为 src/ 根。
# ============================================================
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg)

# ---- Fluent 主题 token 底座（2026-11-19 UI 现代化改版 M0） ----
# 全部界面库 PUBLIC 链接：token/QSS 生成器/窗口 chrome 一处定义
add_library(goodybox_ui_theming STATIC
    theming/FluentTheme.cpp
    theming/FluentTheme.h
)
target_link_libraries(goodybox_ui_theming PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)
if(WIN32)
    target_link_libraries(goodybox_ui_theming PUBLIC dwmapi)
endif()
target_include_directories(goodybox_ui_theming PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- 共享窗口技术（桌面表面注入通道 T-059；贴桌 Z 序协调器 DesktopStack
# 已随悬浮球退役删除——其唯一消费者是球） ----
add_library(goodybox_ui_shared STATIC
    shared/DesktopSharedCanvas.cpp
    shared/DesktopSharedCanvas.h
    shared/DesktopSurfaceHost.cpp
    shared/DesktopSurfaceHost.h
    shared/DesktopAdjustOverlay.cpp
    shared/DesktopAdjustOverlay.h
    shared/DesktopWallpaperProvider.cpp
    shared/DesktopWallpaperProvider.h
)
target_link_libraries(goodybox_ui_shared PUBLIC
    goodybox_core
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    user32
    gdi32
    msimg32
)
target_include_directories(goodybox_ui_shared PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- 截图功能：画布窗口 + 控制器 + 工具栏 + 标注工具 ----
add_library(goodybox_ui_capture STATIC
    capture/CaptureWindow.cpp
    capture/CaptureWindow.h
    capture/CaptureContext.h
    capture/SelectionController.cpp
    capture/SelectionController.h
    capture/AnnotationEditor.cpp
    capture/AnnotationEditor.h
    capture/ToolDrawingController.cpp
    capture/ToolDrawingController.h
    capture/TextEditingController.cpp
    capture/TextEditingController.h
    capture/OcrController.cpp
    capture/OcrController.h
    capture/OcrPanel.cpp
    capture/OcrPanel.h
    capture/OutputController.cpp
    capture/OutputController.h
    capture/ToolBar.cpp
    capture/ToolBar.h
    capture/tools/ToolBase.h
    capture/tools/ShapeTool.h
    capture/tools/SegmentTool.h
    capture/tools/BrushTool.h
    capture/tools/PencilTool.h
    capture/tools/DoodleTool.h
    capture/tools/MosaicTool.h
    capture/tools/TextTool.h
    capture/tools/EraserTool.h
    capture/tools/ToolFactory.h
)
target_link_libraries(goodybox_ui_capture PUBLIC
    goodybox_core
    goodybox_ui_theming
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
)
target_include_directories(goodybox_ui_capture PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- 贴图功能 ----
add_library(goodybox_ui_pin STATIC
    pin/PinWindow.cpp
    pin/PinWindow.h
)
target_link_libraries(goodybox_ui_pin PUBLIC
    goodybox_core
    goodybox_ui_theming
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)
target_include_directories(goodybox_ui_pin PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- 划词翻译功能 ----
add_library(goodybox_ui_translate STATIC
    translate/TranslateCard.cpp
    translate/TranslateCard.h
)
target_link_libraries(goodybox_ui_translate PUBLIC
    goodybox_core
    goodybox_ui_theming
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)
target_include_directories(goodybox_ui_translate PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- DeepSeek Harness 安装向导（T-083；悬浮球三件已随「删球留热键」
# 裁决退役，本库只剩向导，库名沿用） ----
add_library(goodybox_ui_dsh STATIC
    dsh/DshSetupWizard.cpp
    dsh/DshSetupWizard.h
)
target_link_libraries(goodybox_ui_dsh PUBLIC
    goodybox_core
    goodybox_ui_theming
    goodybox_ui_shared
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)
target_include_directories(goodybox_ui_dsh PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- 桌面日历（照搬 rlqd 复刻；注入通道/画布/覆盖层 T-059 起在 ui/shared） ----
add_library(goodybox_ui_calendar STATIC
    calendar/CalendarRenderer.cpp
    calendar/CalendarRenderer.h
    calendar/CalendarPanel.cpp
    calendar/CalendarPanel.h
    calendar/CalendarTodoPanel.cpp
    calendar/CalendarTodoPanel.h
    calendar/TodoAlertDialog.cpp
    calendar/TodoAlertDialog.h
    calendar/CalendarSearchForm.cpp
    calendar/CalendarSearchForm.h
    calendar/CalendarPaintUtils.h
)
target_link_libraries(goodybox_ui_calendar PUBLIC
    goodybox_core
    goodybox_ui_theming
    goodybox_ui_shared
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    user32
    gdi32
)
target_include_directories(goodybox_ui_calendar PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- 桌面收纳盒（T-060 文件夹门户式多盒，共用桌面表面注入通道） ----
add_library(goodybox_ui_box STATIC
    box/BoxRenderer.cpp
    box/BoxRenderer.h
    box/BoxPanel.cpp
    box/BoxPanel.h
    box/BoxAdjustOverlay.cpp
    box/BoxAdjustOverlay.h
    box/BoxManagerDialog.cpp
    box/BoxManagerDialog.h
)
target_link_libraries(goodybox_ui_box PUBLIC
    goodybox_core
    goodybox_ui_theming
    goodybox_ui_shared
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    user32
    gdi32
)
target_include_directories(goodybox_ui_box PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- dsh 常驻窗（T-074：dsh 原样移植——WebView2 宿主 + sidecar 运行时） ----
# （T-078 M1）原 goodybox_ui_dsh（DshWindow/WebView2Host/DshRuntime/
# DshUpdateService 嵌入壳）随主界面切换 dsh 官方 Electron 桌面端退役；
# 库名现由安装向导沿用（见上方 goodybox_ui_dsh 段）。

# ---- 全盘文件秒搜（T-093）：Spotlight 迷你搜索框（引擎在 goodybox_core） ----
add_library(goodybox_ui_search STATIC
    search/SearchWindow.cpp
    search/SearchWindow.h
)
target_link_libraries(goodybox_ui_search PUBLIC
    goodybox_core
    goodybox_ui_theming
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)
target_include_directories(goodybox_ui_search PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- GAH 智能体界面（T-108 M2：手动指令卡全局小卡） ----
add_library(goodybox_ui_agent STATIC
    agent/ManualCommandCard.cpp
    agent/ManualCommandCard.h
)
target_link_libraries(goodybox_ui_agent PUBLIC
    goodybox_ui_theming
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)
target_include_directories(goodybox_ui_agent PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- 设置界面（跨功能配置 UI，由外壳使用） ----
# 2026-11-19 Fluent 改版 M1：SettingCard/ToggleSwitch 为 Win11 设置卡片组件
add_library(goodybox_ui_settings STATIC
    settings/SettingsDialog.cpp
    settings/SettingsDialog.h
    settings/SettingCard.cpp
    settings/SettingCard.h
    settings/HotkeyButton.cpp
    settings/HotkeyButton.h
    settings/ToggleSwitch.cpp
    settings/ToggleSwitch.h
)
target_link_libraries(goodybox_ui_settings PUBLIC
    goodybox_app_infra
    goodybox_core
    goodybox_ui_theming
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)
target_include_directories(goodybox_ui_settings PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- 聚合目标：可执行目标只需链接 goodybox_ui ----
add_library(goodybox_ui INTERFACE)
target_link_libraries(goodybox_ui INTERFACE
    goodybox_ui_theming
    goodybox_ui_agent
    goodybox_ui_capture
    goodybox_ui_pin
    goodybox_ui_translate
    goodybox_ui_calendar
    goodybox_ui_box
    goodybox_ui_dsh
    goodybox_ui_search
    goodybox_ui_settings
    goodybox_ui_shared
)
