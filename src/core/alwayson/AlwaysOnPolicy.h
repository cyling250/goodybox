#pragma once

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace goodybox::alwayson {

// ============================================================
// AlwaysOnPolicy.h：面向个人日常使用的 Windows Always-On 守护纯策略层。
//
// 供 AlwaysOnModule、AgentOutboxModule 与单元测试共享：
// 1. 热读取 <gahHome>/alwayson.json（与 GAH 网页开关单一真相源）；
// 2. 新文件落地白名单过滤（跳过临时/未下完/Office 锁文件）；
// 3. 剪贴板隐私防火墙（密码管理器黑名单 + 密钥/卡号/密码正则拦截）；
// 4. 全屏专注免打扰判定（Win32 官方 SHQueryUserNotificationState）。
// ============================================================

struct AlwaysOnFlags {
    bool morningBrief = true;      // 每天首次唤醒/解锁自动晨报
    bool lockDream = true;         // 锁屏离开时静默整理记忆
    bool fileTriage = true;        // 下载/桌面新文档落地记摘要到 00_Inbox
    bool focusDnd = true;          // 全屏开会/看剧/游戏自动静音
    bool lockNotifyForward = true; // 锁屏离桌时把重要管家通知经 E2EE 转发到手机
    bool clipboardCapture = false; // 默认关：需用户主动开启，带隐私防火墙
};

inline AlwaysOnFlags loadAlwaysOnFlags(const QString &gahHome)
{
    AlwaysOnFlags flags;
    QFile f(gahHome + QStringLiteral("/alwayson.json"));
    if (!f.open(QIODevice::ReadOnly))
        return flags;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return flags;
    const QJsonObject obj = doc.object();
    if (obj.contains(QStringLiteral("morningBrief")) && obj[QStringLiteral("morningBrief")].isBool())
        flags.morningBrief = obj[QStringLiteral("morningBrief")].toBool();
    if (obj.contains(QStringLiteral("lockDream")) && obj[QStringLiteral("lockDream")].isBool())
        flags.lockDream = obj[QStringLiteral("lockDream")].toBool();
    if (obj.contains(QStringLiteral("fileTriage")) && obj[QStringLiteral("fileTriage")].isBool())
        flags.fileTriage = obj[QStringLiteral("fileTriage")].toBool();
    if (obj.contains(QStringLiteral("focusDnd")) && obj[QStringLiteral("focusDnd")].isBool())
        flags.focusDnd = obj[QStringLiteral("focusDnd")].toBool();
    if (obj.contains(QStringLiteral("lockNotifyForward")) && obj[QStringLiteral("lockNotifyForward")].isBool())
        flags.lockNotifyForward = obj[QStringLiteral("lockNotifyForward")].toBool();
    if (obj.contains(QStringLiteral("clipboardCapture")) && obj[QStringLiteral("clipboardCapture")].isBool())
        flags.clipboardCapture = obj[QStringLiteral("clipboardCapture")].toBool();
    return flags;
}

inline bool shouldWatchFileName(const QString &fileName)
{
    const QString name = fileName.trimmed();
    if (name.isEmpty() || name.startsWith(QLatin1Char('.')) || name.startsWith(QStringLiteral("~$")))
        return false;
    const QString lower = name.toLower();
    if (lower.endsWith(QStringLiteral(".tmp"))
        || lower.endsWith(QStringLiteral(".crdownload"))
        || lower.endsWith(QStringLiteral(".part"))
        || lower.endsWith(QStringLiteral(".download"))
        || lower.endsWith(QStringLiteral(".lnk"))
        || lower.endsWith(QStringLiteral(".ini"))) {
        return false;
    }
    const QString ext = QFileInfo(lower).suffix();
    static const QStringList kAllowedExts = {
        QStringLiteral("md"),   QStringLiteral("txt"),  QStringLiteral("pdf"),
        QStringLiteral("doc"),  QStringLiteral("docx"), QStringLiteral("xls"),
        QStringLiteral("xlsx"), QStringLiteral("ppt"),  QStringLiteral("pptx"),
        QStringLiteral("csv"),  QStringLiteral("json"), QStringLiteral("png"),
        QStringLiteral("jpg"),  QStringLiteral("jpeg"),
    };
    return kAllowedExts.contains(ext);
}

inline bool isSensitiveClipboardProcess(const QString &exePathLower)
{
    static const QStringList kBlockedApps = {
        QStringLiteral("keepass"),
        QStringLiteral("1password"),
        QStringLiteral("bitwarden"),
        QStringLiteral("enpass"),
        QStringLiteral("lastpass"),
        QStringLiteral("dashlane"),
        QStringLiteral("roboform"),
        QStringLiteral("credentialuibroker"),
        QStringLiteral("authhost"),
        QStringLiteral("password"),
    };
    for (const QString &kw : kBlockedApps) {
        if (exePathLower.contains(kw))
            return true;
    }
    return false;
}

inline bool shouldCaptureClipboardText(const QString &rawText)
{
    const QString text = rawText.trimmed();
    if (text.isEmpty() || text.size() > 8000)
        return false;

    const bool isUrl = text.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
                       || text.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive);
    // 过短文本（非链接）多为碎片词、验证码或密码，跳过
    if (!isUrl && text.size() < 24)
        return false;

    // 隐私防火墙：拦截常见 API Key、私钥、密码赋值与银行卡号形态
    static const QRegularExpression kSecretRe(
        QStringLiteral("(?:sk-[A-Za-z0-9_-]{16,}|gh[pousr]_[A-Za-z0-9]{20,}|AIza[0-9A-Za-z_-]{25,}|"
                       "AKIA[0-9A-Z]{16}|BEGIN [A-Z ]*PRIVATE KEY|"
                       "(?:^|\\s)(?:password|passwd|pwd|secret|api[_-]?key|token)\\s*[:=]\\s*\\S+|"
                       "(?:^|\\D)(?:\\d[ -]?){16,19}(?:\\D|$))"),
        QRegularExpression::CaseInsensitiveOption);
    if (kSecretRe.match(text).hasMatch())
        return false;

    return true;
}

inline bool isSystemBusyForFocusDnd()
{
#ifdef Q_OS_WIN
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(::SHQueryUserNotificationState(&state))) {
        return state == QUNS_BUSY
               || state == QUNS_RUNNING_D3D_FULL_SCREEN
               || state == QUNS_PRESENTATION_MODE
               || state == QUNS_QUIET_TIME;
    }
#endif
    return false;
}

} // namespace goodybox::alwayson
