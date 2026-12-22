#include "AlwaysOnModule.h"

#include "../AppServices.h"
#include "core/paths/Paths.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QTextStream>
#include <QTime>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#ifdef Q_OS_WIN
#include <wtsapi32.h>
#endif

namespace goodybox {

namespace {

#ifdef Q_OS_WIN
constexpr wchar_t kAlwaysOnWndClass[] = L"GoodyBoxAlwaysOnMsgWnd";

LRESULT CALLBACK alwaysOnWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    auto *self = reinterpret_cast<AlwaysOnModule *>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self)
        return self->handleNativeMessage(hwnd, msg, wParam, lParam);
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

QString foregroundProcessPathLower()
{
    HWND fg = ::GetForegroundWindow();
    if (!fg)
        return {};
    DWORD pid = 0;
    ::GetWindowThreadProcessId(fg, &pid);
    if (!pid)
        return {};
    HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h)
        return {};
    WCHAR buf[1024] = {};
    DWORD len = 1024;
    QString out;
    if (::QueryFullProcessImageNameW(h, 0, buf, &len))
        out = QString::fromWCharArray(buf, static_cast<int>(len)).toLower();
    ::CloseHandle(h);
    return out;
}

bool clipboardHasPrivacyExcludeFormat()
{
    static const UINT fmtExclude = ::RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    static const UINT fmtIgnore = ::RegisterClipboardFormatW(L"Clipboard Viewer Ignore");
    static const UINT fmtHistory = ::RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");

    if (fmtExclude && ::IsClipboardFormatAvailable(fmtExclude))
        return true;
    if (fmtIgnore && ::IsClipboardFormatAvailable(fmtIgnore))
        return true;

    // CanIncludeInClipboardHistory 若显式置 0（DWORD 0），表示源应用禁止记录
    if (fmtHistory && ::IsClipboardFormatAvailable(fmtHistory)) {
        if (::OpenClipboard(nullptr)) {
            bool blocked = false;
            if (HANDLE h = ::GetClipboardData(fmtHistory)) {
                if (const auto *val = static_cast<const DWORD *>(::GlobalLock(h))) {
                    blocked = (*val == 0);
                    ::GlobalUnlock(h);
                }
            }
            ::CloseClipboard();
            if (blocked)
                return true;
        }
    }
    return false;
}
#endif

QString formatFileSize(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
}

bool appendInboxMarkdown(const QString &gahHome, const QString &fileName, const QString &header, const QString &entry)
{
    const QString inboxDir = gahHome + QStringLiteral("/workspace/00_Inbox");
    QDir().mkpath(inboxDir);
    const QString fullPath = inboxDir + QStringLiteral("/") + fileName;
    const bool isNew = !QFileInfo::exists(fullPath);

    QFile f(fullPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return false;
    QTextStream out(&f);
    out.setEncoding(QStringConverter::Utf8);
    if (isNew) {
        out << header << "\n\n";
    }
    out << entry << "\n";
    f.close();
    return true;
}

QString readTextSnippet(const QString &filePath)
{
    const QString ext = QFileInfo(filePath).suffix().toLower();
    if (ext != QStringLiteral("md") && ext != QStringLiteral("txt")
        && ext != QStringLiteral("csv") && ext != QStringLiteral("json")) {
        return {};
    }
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray head = f.read(2048);
    QString text = QString::fromUtf8(head).simplified();
    if (text.size() > 220)
        text = text.left(220) + QStringLiteral("…");
    return text;
}

QSet<QString> snapshotDirFiles(const QString &dirPath)
{
    QSet<QString> res;
    if (dirPath.isEmpty())
        return res;
    const QStringList names = QDir(dirPath).entryList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QString &n : names)
        res.insert(n);
    return res;
}

} // namespace

AlwaysOnModule::AlwaysOnModule(QObject *parent)
    : QObject(parent)
{
}

AlwaysOnModule::~AlwaysOnModule()
{
    shutdown();
}

void AlwaysOnModule::init(AppServices &services)
{
    m_services = &services;
    m_shuttingDown = false;
    m_nam = new QNetworkAccessManager(this);
    services.isScreenLocked = [this] { return m_screenLocked; };

    const QString gahHome = Paths::gahHome();
    QDir().mkpath(gahHome);
    reloadConfig();

    // 监听 alwayson.json 与 GAH 目录变更（网页改完开关无需重启软件即刻生效）
    m_cfgWatcher = new QFileSystemWatcher(this);
    m_cfgWatcher->addPath(gahHome);
    const QString cfgPath = gahHome + QStringLiteral("/alwayson.json");
    if (QFileInfo::exists(cfgPath))
        m_cfgWatcher->addPath(cfgPath);
    connect(m_cfgWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &p) {
        if (QFileInfo::exists(p) && !m_cfgWatcher->files().contains(p))
            m_cfgWatcher->addPath(p);
        reloadConfig();
    });
    connect(m_cfgWatcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        const QString p = Paths::gahHome() + QStringLiteral("/alwayson.json");
        if (QFileInfo::exists(p) && !m_cfgWatcher->files().contains(p))
            m_cfgWatcher->addPath(p);
        reloadConfig();
    });

    m_dirDebounce = new QTimer(this);
    m_dirDebounce->setSingleShot(true);
    m_dirDebounce->setInterval(2500);
    connect(m_dirDebounce, &QTimer::timeout, this, [this] { scanWatchedDirectories(); });

    m_clipDebounce = new QTimer(this);
    m_clipDebounce->setSingleShot(true);
    m_clipDebounce->setInterval(120);
    connect(m_clipDebounce, &QTimer::timeout, this, [this] { handleClipboardUpdate(); });

    setupDirectoryWatchers();
    setupMeetingRecorderWatcher();
    ensureMessageWindow();
    updateClipboardListener();

    // 冷启动 15s 后做一次当日晨报检查（自然日幂等，非首次自动跳过）
    QTimer::singleShot(15000, this, [this] {
        if (!m_shuttingDown)
            maybeTriggerMorningBrief(QStringLiteral("电脑启动就绪"));
    });
}

void AlwaysOnModule::shutdown()
{
    m_shuttingDown = true;
    if (m_recorder.isRecording()) {
        m_recorder.stop();
        writeRecorderStateFile();
    }
    if (m_services)
        m_services->isScreenLocked = {};
    destroyMessageWindow();
    if (m_dirDebounce)
        m_dirDebounce->stop();
    if (m_clipDebounce)
        m_clipDebounce->stop();
}

void AlwaysOnModule::reloadConfig()
{
    m_flags = alwayson::loadAlwaysOnFlags(Paths::gahHome());
    updateClipboardListener();
}

void AlwaysOnModule::ensureMessageWindow()
{
#ifdef Q_OS_WIN
    if (m_hwnd)
        return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = alwaysOnWndProc;
    wc.hInstance = ::GetModuleHandleW(nullptr);
    wc.lpszClassName = kAlwaysOnWndClass;
    ::RegisterClassExW(&wc);

    m_hwnd = ::CreateWindowExW(
        0, kAlwaysOnWndClass, L"GoodyBoxAlwaysOn", 0,
        0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    if (!m_hwnd) {
        qWarning("AlwaysOnModule: 创建消息窗失败（err=%lu）", ::GetLastError());
        return;
    }
    ::SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    m_wtsRegistered = (::WTSRegisterSessionNotification(m_hwnd, NOTIFY_FOR_THIS_SESSION) != FALSE);
    if (!m_wtsRegistered)
        qWarning("AlwaysOnModule: WTSRegisterSessionNotification 失败（err=%lu）", ::GetLastError());
#endif
}

void AlwaysOnModule::destroyMessageWindow()
{
#ifdef Q_OS_WIN
    if (!m_hwnd)
        return;
    if (m_clipboardListening) {
        ::RemoveClipboardFormatListener(m_hwnd);
        m_clipboardListening = false;
    }
    if (m_wtsRegistered) {
        ::WTSUnRegisterSessionNotification(m_hwnd);
        m_wtsRegistered = false;
    }
    ::SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
    ::DestroyWindow(m_hwnd);
    m_hwnd = nullptr;
#endif
}

void AlwaysOnModule::updateClipboardListener()
{
#ifdef Q_OS_WIN
    if (!m_hwnd)
        return;
    if (m_flags.clipboardCapture && !m_clipboardListening) {
        m_clipboardListening = (::AddClipboardFormatListener(m_hwnd) != FALSE);
    } else if (!m_flags.clipboardCapture && m_clipboardListening) {
        ::RemoveClipboardFormatListener(m_hwnd);
        m_clipboardListening = false;
    }
#endif
}

#ifdef Q_OS_WIN
LRESULT AlwaysOnModule::handleNativeMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (m_shuttingDown)
        return ::DefWindowProcW(hwnd, msg, wParam, lParam);

    if (msg == WM_WTSSESSION_CHANGE) {
        if (wParam == WTS_SESSION_LOCK) {
            m_screenLocked = true;
            if (m_flags.lockDream) {
                QTimer::singleShot(1500, this, [this] {
                    if (!m_shuttingDown && m_flags.lockDream) {
                        postAlwaysOnEvent(
                            QStringLiteral("lock_dream"),
                            QStringLiteral("锁屏自动整理"),
                            QStringLiteral("你已离开电脑，后台悄悄整理新对话记忆"));
                    }
                });
            }
        } else if (wParam == WTS_SESSION_UNLOCK) {
            m_screenLocked = false;
            QTimer::singleShot(4000, this, [this] {
                if (!m_shuttingDown)
                    maybeTriggerMorningBrief(QStringLiteral("检测到解锁回到桌面"));
            });
        }
        return 0;
    }

    if (msg == WM_POWERBROADCAST) {
        if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
            QTimer::singleShot(6000, this, [this] {
                if (!m_shuttingDown)
                    maybeTriggerMorningBrief(QStringLiteral("电脑从休眠唤醒"));
            });
        }
        return TRUE;
    }

    if (msg == WM_CLIPBOARDUPDATE) {
        if (m_flags.clipboardCapture && m_clipDebounce)
            m_clipDebounce->start();
        return 0;
    }

    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}
#endif

void AlwaysOnModule::setupDirectoryWatchers()
{
    m_downloadsDir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    m_desktopDir = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    m_knownDownloads = snapshotDirFiles(m_downloadsDir);
    m_knownDesktop = snapshotDirFiles(m_desktopDir);

    m_dirWatcher = new QFileSystemWatcher(this);
    if (!m_downloadsDir.isEmpty() && QDir(m_downloadsDir).exists())
        m_dirWatcher->addPath(m_downloadsDir);
    if (!m_desktopDir.isEmpty() && QDir(m_desktopDir).exists() && m_desktopDir != m_downloadsDir)
        m_dirWatcher->addPath(m_desktopDir);

    connect(m_dirWatcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (!m_shuttingDown && m_flags.fileTriage && m_dirDebounce)
            m_dirDebounce->start();
    });
}

void AlwaysOnModule::scanWatchedDirectories()
{
    if (m_shuttingDown || !m_flags.fileTriage)
        return;

    auto scanOne = [this](const QString &dirPath, const QString &label, QSet<QString> &known) {
        if (dirPath.isEmpty())
            return;
        const QSet<QString> current = snapshotDirFiles(dirPath);
        for (const QString &name : current) {
            if (known.contains(name))
                continue;
            if (!alwayson::shouldWatchFileName(name))
                continue;
            const QString fullPath = QDir(dirPath).filePath(name);
            const QFileInfo fi(fullPath);
            if (!fi.exists() || fi.size() <= 0)
                continue; // 尚未写完，下次再扫
            handleNewFile(label, fullPath);
        }
        known = current;
    };

    scanOne(m_downloadsDir, QStringLiteral("下载"), m_knownDownloads);
    if (m_desktopDir != m_downloadsDir)
        scanOne(m_desktopDir, QStringLiteral("桌面"), m_knownDesktop);
}

void AlwaysOnModule::handleNewFile(const QString &dirLabel, const QString &filePath)
{
    const QFileInfo fi(filePath);
    const QDateTime now = QDateTime::currentDateTime();
    const QString dateStr = now.toString(QStringLiteral("yyyy-MM-dd"));
    const QString timeStr = now.toString(QStringLiteral("HH:mm"));
    const QString snippet = readTextSnippet(filePath);

    QString entry = QStringLiteral("- [%1] **%2**（%3 · %4）\n  - 原路径：`%5`")
                        .arg(timeStr, fi.fileName(), dirLabel, formatFileSize(fi.size()),
                             QDir::toNativeSeparators(filePath));
    if (!snippet.isEmpty())
        entry += QStringLiteral("\n  - 内容预览：%1").arg(snippet);

    const QString inboxFile = QStringLiteral("新文件速记-%1.md").arg(dateStr);
    const QString header = QStringLiteral("# 新文件速记（%1）\n\n> 由智能守护自动记录，原文件保持原地未移动。").arg(dateStr);
    if (appendInboxMarkdown(Paths::gahHome(), inboxFile, header, entry)) {
        postAlwaysOnEvent(
            QStringLiteral("file_landed"),
            QStringLiteral("%1新文件：%2").arg(dirLabel, fi.fileName()),
            QStringLiteral("已记入收件箱 %1（原文件未移动）").arg(inboxFile));
    }
}

void AlwaysOnModule::handleClipboardUpdate()
{
    if (m_shuttingDown || !m_flags.clipboardCapture)
        return;

#ifdef Q_OS_WIN
    if (clipboardHasPrivacyExcludeFormat())
        return;
    const QString fgExe = foregroundProcessPathLower();
    if (alwayson::isSensitiveClipboardProcess(fgExe))
        return;
#endif

    QClipboard *clip = QGuiApplication::clipboard();
    if (!clip)
        return;
    const QString text = clip->text().trimmed();
    if (!alwayson::shouldCaptureClipboardText(text))
        return;

    const QByteArray hash = QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256);
    if (hash == m_lastClipHash)
        return;
    m_lastClipHash = hash;

    const QDateTime now = QDateTime::currentDateTime();
    const QString dateStr = now.toString(QStringLiteral("yyyy-MM-dd"));
    const QString timeStr = now.toString(QStringLiteral("HH:mm"));
    QString preview = text;
    preview.replace(QLatin1Char('\r'), QString());
    if (preview.size() > 600)
        preview = preview.left(600) + QStringLiteral("…");

    const QString entry = QStringLiteral("- [%1] %2").arg(timeStr, preview.replace(QLatin1Char('\n'), QStringLiteral("\n  ")));
    const QString inboxFile = QStringLiteral("剪贴板收集-%1.md").arg(dateStr);
    const QString header = QStringLiteral("# 剪贴板灵感收集（%1）\n\n> 已自动过滤密码软件与敏感凭据。").arg(dateStr);
    if (appendInboxMarkdown(Paths::gahHome(), inboxFile, header, entry)) {
        const QString brief = text.simplified().left(48);
        postAlwaysOnEvent(
            QStringLiteral("clipboard_saved"),
            QStringLiteral("已收集一条剪贴板内容"),
            brief + (text.size() > 48 ? QStringLiteral("…") : QString()));
    }
}

void AlwaysOnModule::maybeTriggerMorningBrief(const QString &reason)
{
    if (!m_flags.morningBrief)
        return;
    const QDate today = QDate::currentDate();
    if (m_lastMorningTriggerDate == today)
        return;
    const int hour = QTime::currentTime().hour();
    if (hour < 5 || hour > 14)
        return; // 仅在白天早间窗口（05:00-14:59）自动触发，避免深夜误发晨报
    m_lastMorningTriggerDate = today;
    postAlwaysOnEvent(QStringLiteral("morning_brief"), QStringLiteral("早起晨报"), reason);
}

void AlwaysOnModule::postAlwaysOnEvent(const QString &type,
                                       const QString &title,
                                       const QString &detail)
{
    if (!m_services || !m_services->gahGatewayUrl || !m_nam)
        return;
    const QString rawUrl = m_services->gahGatewayUrl();
    if (rawUrl.isEmpty())
        return;

    const QUrl parsed(rawUrl);
    const QString token = QUrlQuery(parsed).queryItemValue(QStringLiteral("token"));
    QUrl target = parsed;
    target.setPath(QStringLiteral("/alwayson/event"));
    target.setQuery(QString());

    QNetworkRequest req(target);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    if (!token.isEmpty())
        req.setRawHeader("Authorization", QByteArray("Bearer ") + token.toUtf8());

    QJsonObject payload;
    payload.insert(QStringLiteral("type"), type);
    payload.insert(QStringLiteral("title"), title);
    payload.insert(QStringLiteral("detail"), detail);

    QNetworkReply *reply = m_nam->post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

void AlwaysOnModule::setupMeetingRecorderWatcher()
{
    const QString meetDir = Paths::gahHome() + QStringLiteral("/meetings");
    QDir().mkpath(meetDir);
    writeRecorderStateFile();

    m_meetingWatcher = new QFileSystemWatcher(this);
    m_meetingWatcher->addPath(meetDir);
    const QString cmdPath = meetDir + QStringLiteral("/recorder-cmd.json");
    if (QFileInfo::exists(cmdPath))
        m_meetingWatcher->addPath(cmdPath);

    connect(m_meetingWatcher, &QFileSystemWatcher::directoryChanged, this, [this, cmdPath] {
        if (QFileInfo::exists(cmdPath) && !m_meetingWatcher->files().contains(cmdPath))
            m_meetingWatcher->addPath(cmdPath);
        handleRecorderCommandFile();
    });
    connect(m_meetingWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &p) {
        if (QFileInfo::exists(p) && !m_meetingWatcher->files().contains(p))
            m_meetingWatcher->addPath(p);
        handleRecorderCommandFile();
    });
}

void AlwaysOnModule::handleRecorderCommandFile()
{
    if (m_shuttingDown)
        return;
    const QString meetDir = Paths::gahHome() + QStringLiteral("/meetings");
    const QString cmdPath = meetDir + QStringLiteral("/recorder-cmd.json");
    QFile f(cmdPath);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (!doc.isObject())
        return;
    const QJsonObject obj = doc.object();
    const qint64 tsMs = static_cast<qint64>(obj.value(QStringLiteral("tsMs")).toDouble(0));
    if (tsMs <= m_lastRecorderCmdTs)
        return;
    m_lastRecorderCmdTs = tsMs;
    const QString action = obj.value(QStringLiteral("action")).toString();

    if (action == QStringLiteral("start")) {
        if (m_recorder.isRecording()) {
            writeRecorderStateFile();
            return;
        }
        const QString name = QStringLiteral("meeting-%1.wav")
                                 .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
        const QString wavPath = meetDir + QStringLiteral("/") + name;
        QString err;
        if (m_recorder.start(wavPath, &err)) {
            writeRecorderStateFile();
            if (m_services && m_services->notify)
                m_services->notify(QStringLiteral("会议离线录音"),
                                   QStringLiteral("正在录制系统音频（%1），全程本地离线不上传。").arg(name));
        } else {
            writeRecorderStateFile(err);
        }
    } else if (action == QStringLiteral("stop")) {
        const QString stopped = m_recorder.stop();
        writeRecorderStateFile();
        if (!stopped.isEmpty() && m_services && m_services->notify) {
            m_services->notify(QStringLiteral("会议录音已保存"),
                               QStringLiteral("已保存到 %1，可在控制台一键转写并生成纪要。")
                                   .arg(QFileInfo(stopped).fileName()));
        }
    }
}

void AlwaysOnModule::writeRecorderStateFile(const QString &errorMsg)
{
    const QString meetDir = Paths::gahHome() + QStringLiteral("/meetings");
    QDir().mkpath(meetDir);
    QJsonObject obj;
    obj.insert(QStringLiteral("recording"), m_recorder.isRecording());
    obj.insert(QStringLiteral("file"), QFileInfo(m_recorder.currentFile()).fileName());
    obj.insert(QStringLiteral("startedAtMs"), static_cast<double>(m_recorder.startedAtMs()));
    obj.insert(QStringLiteral("error"), errorMsg);

    const QString target = meetDir + QStringLiteral("/recorder-state.json");
    const QString tmp = target + QStringLiteral(".tmp");
    QFile f(tmp);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        f.close();
        QFile::remove(target);
        QFile::rename(tmp, target);
    }
}

} // namespace goodybox
