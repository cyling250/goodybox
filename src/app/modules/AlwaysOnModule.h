#pragma once

#include "../IFeatureModule.h"
#include "core/alwayson/AlwaysOnPolicy.h"
#include "core/audio/WasapiRecorder.h"

#include <QByteArray>
#include <QDate>
#include <QObject>
#include <QSet>
#include <QString>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

class QFileSystemWatcher;
class QNetworkAccessManager;
class QTimer;

namespace goodybox {

// ============================================================
// AlwaysOnModule：Windows 原生零轮询智能守护模块。
//
// 通过极轻量隐藏消息窗 + 目录监听器，把系统级事件无缝桥接到 GAH：
//   * WTS_SESSION_LOCK        → 静默触发锁屏记忆整理（2h 冷却）
//   * WTS_SESSION_UNLOCK /
//     WM_POWERBROADCAST       → 每日首次唤醒触发早起晨报（自然日幂等）
//   * QFileSystemWatcher      → 下载/桌面新文档落地自动记摘要到 00_Inbox
//   * WM_CLIPBOARDUPDATE      → 可选剪贴板灵感收集（默认关，四重隐私拦截）
//
// 所有开关均热读 <gahHome>/alwayson.json，网页端切换开关无需重启软件。
// ============================================================
class AlwaysOnModule : public QObject, public IFeatureModule
{
    Q_OBJECT
public:
    explicit AlwaysOnModule(QObject *parent = nullptr);
    ~AlwaysOnModule() override;

    QString id() const override { return QStringLiteral("alwayson"); }
    void init(AppServices &services) override;
    void shutdown() override;

#ifdef Q_OS_WIN
    LRESULT handleNativeMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif

private:
    void reloadConfig();
    void ensureMessageWindow();
    void destroyMessageWindow();
    void updateClipboardListener();
    void setupDirectoryWatchers();
    void scanWatchedDirectories();
    void handleNewFile(const QString &dirLabel, const QString &filePath);
    void handleClipboardUpdate();
    void maybeTriggerMorningBrief(const QString &reason);
    void postAlwaysOnEvent(const QString &type,
                           const QString &title,
                           const QString &detail);
    void setupMeetingRecorderWatcher();
    void handleRecorderCommandFile();
    void writeRecorderStateFile(const QString &errorMsg = QString());

    AppServices *m_services = nullptr;
    alwayson::AlwaysOnFlags m_flags;
    QFileSystemWatcher *m_cfgWatcher = nullptr;
    QFileSystemWatcher *m_dirWatcher = nullptr;
    QFileSystemWatcher *m_meetingWatcher = nullptr;
    WasapiRecorder m_recorder;
    qint64 m_lastRecorderCmdTs = 0;
    QTimer *m_dirDebounce = nullptr;
    QTimer *m_clipDebounce = nullptr;
    QNetworkAccessManager *m_nam = nullptr;

    QString m_downloadsDir;
    QString m_desktopDir;
    QSet<QString> m_knownDownloads;
    QSet<QString> m_knownDesktop;
    QByteArray m_lastClipHash;
    QDate m_lastMorningTriggerDate;
    bool m_clipboardListening = false;
    bool m_screenLocked = false;
    bool m_shuttingDown = false;

#ifdef Q_OS_WIN
    HWND m_hwnd = nullptr;
    bool m_wtsRegistered = false;
#endif
};

} // namespace goodybox
