#pragma once

#ifdef _WIN32 // Q_OS_WIN 要等 Qt 头才定义，此处用编译器内置宏
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h> // OwnWriteGuard 用例读 GetClipboardSequenceNumber（先于 Qt）
#endif

#include <QtTest/QtTest>

#include <cstring>
#include <cwchar>
#include <functional>
#include <memory>
#include <vector>
#include <QSet>
#include "core/agentharness/AgentHarness.h"
#include "core/annotation/AnnotationCanvas.h"
#include "core/calendar/CalendarLayout.h"
#include "core/box/BoxLayout.h"
#include "core/box/BoxCatalog.h"
#include "mcpserver/McpTools.h"
#include "mcpserver/McpModules.h"
#include "core/calendar/CalendarSettings.h"
#include "core/calendar/CalendarTheme.h"
#include "core/calendar/CalendarTaskStore.h"
#include "core/calendar/ChineseCalendar.h"
#include "core/calendar/TodoProposal.h"
#include "core/calendar/TodoScheduler.h"
#include "core/annotation/AnnotationItem.h"
#include "core/annotation/AnnotationPainter.h"
#include "core/capture/QrScanner.h"
#include "core/hotkey/HotKeyNames.h"
#include "core/monitor/ActivityStore.h"
#include "core/monitor/ClipboardCodec.h"
#include "core/monitor/ClipboardListener.h" // 批1：防抖分发/回包补拍决策纯函数直测
#include "core/monitor/ImeCommitDetector.h"
#include "core/monitor/InputActivityMonitor.h"
#include "core/monitor/OwnWriteGuard.h"
#include "core/monitor/SnapshotOcrPipeline.h"
#include "core/monitor/TextMirrorMonitor.h"
#include "core/monitor/UiaTextReader.h"
#include "core/ocr/RapidOcrService.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "core/sync/SyncEngine.h" // T-130 待办云同步域逻辑（SyncTypes/SyncState 随之）
#include "core/update/UpdateChecker.h"
#include "core/update/UpdateDownloader.h" // 批1：下载收尾判定纯函数直测
#include "app/CaptureHistoryJob.h"
#include "app/modules/AgentInboxModule.h" // 批4：收件表超限淘汰序纯函数直测
#include "app/modules/GahModule.h"        // 批4：DSH 清场一次性判定纯函数直测
#include "core/translation/Languages.h"
#include "core/translation/Translator.h"
#include "core/translation/SelectionTranslator.h" // 批 R3-3：decidePoll 纯函数直测
#include "core/box/IconService.h"                 // 批 R3-3：normalizeIconAlpha 纯函数直测
#include "ui/ThemeColors.h"
#include "ui/theming/FluentTheme.h"
#include "ui/capture/OutputController.h" // 保存默认文件名纯逻辑用例
#include "core/search/FileIndex.h"       // T-093 全盘秒搜域逻辑
#include "core/search/SearchQuery.h"
#include "core/search/SearchEngine.h"    // 批 2：reconcileVolumes 纯函数直测
#include "core/search/SnapshotSearcher.h"
#include "core/search/UsnJournal.h"      // 批 1：usn_detail 解析纯函数直测

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply> // 批1：UpdateDownloader 错误码枚举用例
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>

using namespace goodybox;

// 各域测试入口（定义于各 domain_*.cpp；main.cpp 顺序 qExec 并聚合失败数）
int runAnnotationTests(int argc, char *argv[]);
int runTranslationTests(int argc, char *argv[]);
int runMonitorTests(int argc, char *argv[]);
int runCalendarTests(int argc, char *argv[]);
int runMcpTests(int argc, char *argv[]);
int runSearchUsnTests(int argc, char *argv[]);
int runSyncTests(int argc, char *argv[]);
int runAgentHarnessTests(int argc, char *argv[]);
int runCaptureHistoryTests(int argc, char *argv[]);
int runBoxTests(int argc, char *argv[]);
int runSettingsTests(int argc, char *argv[]);
int runThemeTests(int argc, char *argv[]);
int runPathsTests(int argc, char *argv[]);
