// ============================================================
// 域逻辑单元测试入口：顺序 qExec 十三个域测试类，聚合失败数（任一失败 → 非 0 退出）
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include <QtWidgets/QApplication>

#include "test_common.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    int status = 0;
    status |= runAnnotationTests(argc, argv);
    status |= runTranslationTests(argc, argv);
    status |= runMonitorTests(argc, argv);
    status |= runCalendarTests(argc, argv);
    status |= runMcpTests(argc, argv);
    status |= runSearchUsnTests(argc, argv);
    status |= runSyncTests(argc, argv);
    status |= runAgentHarnessTests(argc, argv);
    status |= runCaptureHistoryTests(argc, argv);
    status |= runBoxTests(argc, argv);
    status |= runSettingsTests(argc, argv);
    status |= runThemeTests(argc, argv);
    status |= runPathsTests(argc, argv);
    return status;
}
