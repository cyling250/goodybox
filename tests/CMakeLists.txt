# 域逻辑单元测试（QtTest，无 GUI）：标注画板/OCR 行序、翻译辅助与 <think>
# 清洗、更新版本比较、日历农历、收纳盒、监控与剪贴板编解码、MCP 工具校验、
# 全盘秒搜（USN 记录解析/查询解析）与五组热键矩阵。
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Test)

add_executable(goodybox_domain_tests
    main.cpp
    test_common.h
    domain_annotation.cpp
    domain_translation.cpp
    domain_monitor.cpp
    domain_calendar.cpp
    domain_mcp.cpp
    domain_search_usn.cpp
    domain_sync.cpp
    domain_agent_harness.cpp
    domain_capture_history.cpp
    domain_box.cpp
    domain_settings.cpp
    domain_theme.cpp
    domain_paths.cpp
)
target_link_libraries(goodybox_domain_tests PRIVATE
    goodybox_app_infra  # AppServices/FeatureRegistry（链接库目标，不再手抄源文件）
    goodybox_core
    goodybox_ui_theming # FluentTheme/ThemeColors（主题 token 用例直接依赖）
    goodybox_mcpserver  # MCP 能力桥工具（活动数据/日报月报落盘用例）
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
)
target_include_directories(goodybox_domain_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../src"
)

# 二维码识别回归测试夹具（生成器脚本一次性生成，测试只依赖解码结果）
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/fixtures/qr_test.png"
               "${CMAKE_CURRENT_BINARY_DIR}/fixtures/qr_test.png" COPYONLY)
# 夹具同时落到测试 exe 目录：用例按 applicationDirPath 定位，换工作目录直跑
# exe 也能找到；configure_file 不支持生成器表达式，只能 POST_BUILD 拷
add_custom_command(TARGET goodybox_domain_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:goodybox_domain_tests>/fixtures"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_BINARY_DIR}/fixtures/qr_test.png"
            "$<TARGET_FILE_DIR:goodybox_domain_tests>/fixtures/qr_test.png"
)

add_test(NAME domain_tests COMMAND goodybox_domain_tests)
# Windows 下运行需 Qt DLL（Qt6Test/Qt6Core 等）在 PATH 中： prepend 本地 Qt 套件 bin
set_tests_properties(domain_tests PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${CMAKE_PREFIX_PATH}/bin"
)
