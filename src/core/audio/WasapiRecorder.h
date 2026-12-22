#pragma once

#include <QString>
#include <atomic>
#include <cstdint>
#include <thread>

namespace goodybox {

// ============================================================
// WasapiRecorder：纯 Win32 WASAPI Loopback 系统音频离线录制器。
//
// 无需安装虚拟声卡或第三方录屏软件，直接抓取 Windows 默认播放设备的
// 环回音频（线上会议、网课、播客），实时下混为单声道并线性重采样至
// 16kHz 16-bit PCM WAV（与 whisper.cpp 离线转写引擎原生兼容）。
// ============================================================
class WasapiRecorder
{
public:
    WasapiRecorder() = default;
    ~WasapiRecorder();

    WasapiRecorder(const WasapiRecorder &) = delete;
    WasapiRecorder &operator=(const WasapiRecorder &) = delete;

    bool start(const QString &wavPath, QString *errorOut = nullptr);
    QString stop();

    bool isRecording() const { return m_recording.load(); }
    QString currentFile() const { return m_currentFile; }
    qint64 startedAtMs() const { return m_startedAtMs; }

private:
    void captureLoop(QString wavPath);

    std::atomic<bool> m_stopRequested{false};
    std::atomic<bool> m_recording{false};
    std::thread m_worker;
    QString m_currentFile;
    QString m_lastError;
    qint64 m_startedAtMs = 0;
};

} // namespace goodybox
