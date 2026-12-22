# ============================================================
# goodybox_app：应用层——组合根基础设施 + 功能模块目标。
#
# 目标划分（兑现 README「拔插功能 = 组合根删一处 add() + CMake 删一个目标」）：
#   * goodybox_app_infra      组合根基础设施（AppServices / FeatureRegistry /
#                             IFeatureModule），供可执行与单元测试共用（测试
#                             目标不再手抄源文件）；
#   * goodybox_module_<id>    一个功能模块一个静态库（模块源 + 其界面库），
#                             拔插功能 = 可执行链接行增删一个模块目标；
#   * goodybox_modules        聚合接口目标，可执行只链接它。
# ============================================================
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

# ---- 组合根基础设施 ----
add_library(goodybox_app_infra STATIC
    AppServices.cpp
    AppServices.h
    CrashReporter.cpp
    CrashReporter.h
    FeatureRegistry.h
    IFeatureModule.h
)
target_link_libraries(goodybox_app_infra PUBLIC
    goodybox_core
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)
target_include_directories(goodybox_app_infra PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ---- 功能模块：截图（模块源 + 其界面库） ----
add_library(goodybox_module_capture STATIC
    modules/CaptureModule.cpp
    modules/CaptureModule.h
)
target_link_libraries(goodybox_module_capture PUBLIC
    goodybox_app_infra
    goodybox_ui_capture
)

# ---- 功能模块：贴图 ----
add_library(goodybox_module_pin STATIC
    modules/PinModule.cpp
    modules/PinModule.h
)
target_link_libraries(goodybox_module_pin PUBLIC
    goodybox_app_infra
    goodybox_ui_pin
)

# ---- 功能模块：划词翻译 ----
add_library(goodybox_module_selectiontranslate STATIC
    modules/SelectionTranslateModule.cpp
    modules/SelectionTranslateModule.h
)
target_link_libraries(goodybox_module_selectiontranslate PUBLIC
    goodybox_app_infra
    goodybox_ui_translate
)

# ---- 功能模块：桌面日历（注入式贴壁纸日历） ----
add_library(goodybox_module_calendar STATIC
    modules/CalendarModule.cpp
    modules/CalendarModule.h
)
target_link_libraries(goodybox_module_calendar PUBLIC
    goodybox_app_infra
    goodybox_ui_calendar
)

# ---- 功能模块：桌面收纳盒（T-059：贴壁纸虚拟文件夹） ----
add_library(goodybox_module_box STATIC
    modules/BoxModule.cpp
    modules/BoxModule.h
)
target_link_libraries(goodybox_module_box PUBLIC
    goodybox_app_infra
    goodybox_ui_box
)

# ---- 功能模块：活动监控（无独立窗口，仅 core 服务接线） ----
add_library(goodybox_module_activitymonitor STATIC
    modules/ActivityMonitorModule.cpp
    modules/ActivityMonitorModule.h
)
target_link_libraries(goodybox_module_activitymonitor PUBLIC
    goodybox_app_infra
)

# ---- 功能模块：全盘文件秒搜（T-093：$MFT 直读索引 + Alt+Q 搜索框） ----
add_library(goodybox_module_search STATIC
    modules/SearchModule.cpp
    modules/SearchModule.h
)
target_link_libraries(goodybox_module_search PUBLIC
    goodybox_app_infra
    goodybox_ui_search
)

# ---- 功能模块：GAH 智能体宿主（T-108：拉起/保活自研侧车 gah/；无独立窗口） ----
add_library(goodybox_module_gah STATIC
    modules/GahModule.cpp
    modules/GahModule.h
)
target_link_libraries(goodybox_module_gah PUBLIC
    goodybox_app_infra
    goodybox_ui_theming # T-139：网页主题跟随应用（颜色模式+方向 accent 经 ui-theme.json）
)

# ---- 功能模块：agent 收件表（T-108 M2：手动指令卡/60s 排空/退避死信角标） ----
add_library(goodybox_module_agentinbox STATIC
    modules/AgentInboxModule.cpp
    modules/AgentInboxModule.h
)
target_link_libraries(goodybox_module_agentinbox PUBLIC
    goodybox_app_infra
    goodybox_ui_agent
)

# ---- 功能模块：agent 发件箱（T-108 M2：outbox watcher/节流派发） ----
add_library(goodybox_module_agentoutbox STATIC
    modules/AgentOutboxModule.cpp
    modules/AgentOutboxModule.h
)
target_link_libraries(goodybox_module_agentoutbox PUBLIC
    goodybox_app_infra
)
if(WIN32)
    target_link_libraries(goodybox_module_agentoutbox PRIVATE shell32)
endif()

# ---- 功能模块：Windows Always-On 智能守护（锁屏/唤醒/新文件/剪贴板隐私过滤） ----
add_library(goodybox_module_alwayson STATIC
    modules/AlwaysOnModule.cpp
    modules/AlwaysOnModule.h
)
target_link_libraries(goodybox_module_alwayson PUBLIC
    goodybox_app_infra
    Qt6::Network
)
if(WIN32)
    target_link_libraries(goodybox_module_alwayson PRIVATE wtsapi32 shell32 user32)
endif()

# ---- 功能模块：待办云同步（T-130：SyncModule 对账引擎 + SyncClient HTTP） ----
add_library(goodybox_module_sync STATIC
    modules/sync/SyncModule.cpp
    modules/sync/SyncModule.h
    modules/sync/SyncClient.cpp
    modules/sync/SyncClient.h
)
target_link_libraries(goodybox_module_sync PUBLIC
    goodybox_app_infra
    Qt6::Network
)

# ---- 聚合目标：可执行只链接 goodybox_modules ----
add_library(goodybox_modules INTERFACE)
target_link_libraries(goodybox_modules INTERFACE
    goodybox_module_capture
    goodybox_module_pin
    goodybox_module_selectiontranslate
    goodybox_module_activitymonitor
    goodybox_module_calendar
    goodybox_module_box
    goodybox_module_gah
    goodybox_module_agentinbox
    goodybox_module_agentoutbox
    goodybox_module_alwayson
    goodybox_module_search
    goodybox_module_sync
)
