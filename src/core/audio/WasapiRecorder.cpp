#include "WasapiRecorder.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <ksmedia.h>
#endif

namespace goodybox {

namespace {

constexpr uint32_t kTargetRate = 16000;
constexpr uint16_t kTargetChannels = 1;
constexpr uint16_t kTargetBits = 16;

struct WavHeader {
    char riff[4] = {'R', 'I', 'F', 'F'};
    uint32_t chunkSize = 36;
    char wave[4] = {'W', 'A', 'V', 'E'};
    char fmt[4] = {'f', 'm', 't', ' '};
    uint32_t fmtSize = 16;
    uint16_t audioFormat = 1; // PCM
    uint16_t numChannels = kTargetChannels;
    uint32_t sampleRate = kTargetRate;
    uint32_t byteRate = kTargetRate * kTargetChannels * (kTargetBits / 8);
    uint16_t blockAlign = kTargetChannels * (kTargetBits / 8);
    uint16_t bitsPerSample = kTargetBits;
    char data[4] = {'d', 'a', 't', 'a'};
    uint32_t dataSize = 0;
};

int16_t clampFloatToInt16(float sample)
{
    const float clamped = std::max(-1.0f, std::min(1.0f, sample));
    return static_cast<int16_t>(std::lrintf(clamped * 32767.0f));
}

} // namespace

WasapiRecorder::~WasapiRecorder()
{
    stop();
}

bool WasapiRecorder::start(const QString &wavPath, QString *errorOut)
{
    if (m_recording.load()) {
        if (errorOut)
            *errorOut = QStringLiteral("已在录制中");
        return false;
    }
    if (m_worker.joinable())
        m_worker.join();

    QDir().mkpath(QFileInfo(wavPath).absolutePath());
    m_stopRequested.store(false);
    m_lastError.clear();
    m_currentFile = wavPath;
    m_startedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_recording.store(true);

    m_worker = std::thread([this, wavPath] { captureLoop(wavPath); });
    return true;
}

QString WasapiRecorder::stop()
{
    m_stopRequested.store(true);
    if (m_worker.joinable())
        m_worker.join();
    m_recording.store(false);
    return m_currentFile;
}

void WasapiRecorder::captureLoop(QString wavPath)
{
#ifdef Q_OS_WIN
    const HRESULT hrCom = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comInited = SUCCEEDED(hrCom);

    IMMDeviceEnumerator *enumerator = nullptr;
    IMMDevice *device = nullptr;
    IAudioClient *audioClient = nullptr;
    IAudioCaptureClient *captureClient = nullptr;
    WAVEFORMATEX *pwfx = nullptr;

    auto cleanup = [&] {
        if (audioClient) {
            audioClient->Stop();
            audioClient->Release();
        }
        if (captureClient)
            captureClient->Release();
        if (pwfx)
            ::CoTaskMemFree(pwfx);
        if (device)
            device->Release();
        if (enumerator)
            enumerator->Release();
        if (comInited)
            ::CoUninitialize();
        m_recording.store(false);
    };

    HRESULT hr = ::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                    __uuidof(IMMDeviceEnumerator),
                                    reinterpret_cast<void **>(&enumerator));
    if (FAILED(hr) || !enumerator) {
        m_lastError = QStringLiteral("无法初始化音频设备枚举器");
        cleanup();
        return;
    }

    hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    if (FAILED(hr) || !device) {
        m_lastError = QStringLiteral("未找到默认音频播放设备");
        cleanup();
        return;
    }

    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                          reinterpret_cast<void **>(&audioClient));
    if (FAILED(hr) || !audioClient) {
        m_lastError = QStringLiteral("无法激活 WASAPI 音频客户端");
        cleanup();
        return;
    }

    hr = audioClient->GetMixFormat(&pwfx);
    if (FAILED(hr) || !pwfx) {
        m_lastError = QStringLiteral("无法读取系统混音格式");
        cleanup();
        return;
    }

    // 100ms 缓冲区 + Loopback 环回抓取标志
    const REFERENCE_TIME hnsRequestedDuration = 1000000;
    hr = audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                 hnsRequestedDuration, 0, pwfx, nullptr);
    if (FAILED(hr)) {
        m_lastError = QStringLiteral("WASAPI Loopback 初始化失败");
        cleanup();
        return;
    }

    hr = audioClient->GetService(__uuidof(IAudioCaptureClient),
                                 reinterpret_cast<void **>(&captureClient));
    if (FAILED(hr) || !captureClient) {
        m_lastError = QStringLiteral("无法获取音频捕获通道");
        cleanup();
        return;
    }

    QFile outFile(wavPath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        m_lastError = QStringLiteral("无法创建录音文件");
        cleanup();
        return;
    }

    WavHeader hdr;
    outFile.write(reinterpret_cast<const char *>(&hdr), sizeof(hdr));
    uint64_t totalDataBytes = 0;

    bool isFloat = (pwfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
    if (pwfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE && pwfx->cbSize >= 22) {
        const auto *ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(pwfx);
        isFloat = (::IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != FALSE);
    }
    const uint32_t srcRate = pwfx->nSamplesPerSec > 0 ? pwfx->nSamplesPerSec : 48000;
    const uint16_t srcChannels = pwfx->nChannels > 0 ? pwfx->nChannels : 2;
    const uint16_t srcBits = pwfx->wBitsPerSample > 0 ? pwfx->wBitsPerSample : 32;
    const double step = static_cast<double>(srcRate) / static_cast<double>(kTargetRate);

    hr = audioClient->Start();
    if (FAILED(hr)) {
        outFile.close();
        m_lastError = QStringLiteral("启动录音失败");
        cleanup();
        return;
    }

    std::vector<float> monoBuf;
    std::vector<int16_t> outPcm;
    double phase = 0.0;

    while (!m_stopRequested.load()) {
        ::Sleep(25);
        UINT32 packetFrames = 0;
        while (SUCCEEDED(captureClient->GetNextPacketSize(&packetFrames)) && packetFrames > 0) {
            BYTE *data = nullptr;
            UINT32 numFrames = 0;
            DWORD flags = 0;
            if (FAILED(captureClient->GetBuffer(&data, &numFrames, &flags, nullptr, nullptr)))
                break;

            monoBuf.resize(numFrames);
            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !data;
            if (silent) {
                std::fill(monoBuf.begin(), monoBuf.end(), 0.0f);
            } else if (isFloat && srcBits == 32) {
                const auto *f = reinterpret_cast<const float *>(data);
                for (UINT32 i = 0; i < numFrames; ++i) {
                    float sum = 0.0f;
                    for (uint16_t c = 0; c < srcChannels; ++c)
                        sum += f[i * srcChannels + c];
                    monoBuf[i] = sum / static_cast<float>(srcChannels);
                }
            } else if (!isFloat && srcBits == 16) {
                const auto *s = reinterpret_cast<const int16_t *>(data);
                for (UINT32 i = 0; i < numFrames; ++i) {
                    float sum = 0.0f;
                    for (uint16_t c = 0; c < srcChannels; ++c)
                        sum += static_cast<float>(s[i * srcChannels + c]) / 32768.0f;
                    monoBuf[i] = sum / static_cast<float>(srcChannels);
                }
            } else {
                std::fill(monoBuf.begin(), monoBuf.end(), 0.0f);
            }

            captureClient->ReleaseBuffer(numFrames);

            // 线性重采样到 16kHz 单声道 16-bit PCM
            outPcm.clear();
            while (phase < static_cast<double>(numFrames)) {
                const size_t idx0 = static_cast<size_t>(phase);
                const size_t idx1 = std::min(idx0 + 1, monoBuf.size() - 1);
                const float frac = static_cast<float>(phase - static_cast<double>(idx0));
                const float sample = monoBuf[idx0] * (1.0f - frac) + monoBuf[idx1] * frac;
                outPcm.push_back(clampFloatToInt16(sample));
                phase += step;
            }
            phase -= static_cast<double>(numFrames);

            if (!outPcm.empty()) {
                const qint64 written = outFile.write(
                    reinterpret_cast<const char *>(outPcm.data()),
                    static_cast<qint64>(outPcm.size() * sizeof(int16_t)));
                if (written > 0)
                    totalDataBytes += static_cast<uint64_t>(written);
            }
        }
    }

    // 回填 WAV RIFF 数据长度头
    const uint32_t dataSz = totalDataBytes > 0xFFFFFFFFULL ? 0xFFFFFFFFU : static_cast<uint32_t>(totalDataBytes);
    hdr.dataSize = dataSz;
    hdr.chunkSize = 36 + dataSz;
    outFile.seek(0);
    outFile.write(reinterpret_cast<const char *>(&hdr), sizeof(hdr));
    outFile.flush();
    outFile.close();

    cleanup();
#else
    Q_UNUSED(wavPath);
    m_recording.store(false);
#endif
}

} // namespace goodybox
