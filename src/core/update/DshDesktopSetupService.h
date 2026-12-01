#pragma once

#include <QByteArray>
#include <QFile>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace goodybox {

// ============================================================
// 纯函数与纯数据（domain_tests 共用，无 IO）——官方 stable 更新源的
// feed 解析、断点续传响应判定、SHA-512 摘要比对、桌面端安装位路径。
//
// 官方 feed（https://download.deepseek.com/dsh-desk/feeds/win-x64/stable.yml）
// 是 electron-builder 通用源 YAML，校验值/直链以折叠标量（>-）书写：
//   version: 0.2.2-rc.5
//   files:
//     - url: >-
//         https://download.deepseek.com/dsh-desk/bin/win-x64/stable/…exe
//       size: 299594368
//       sha512: >-
//         <base64>
//   path: >- …            （顶层兜底，值与 files 一致）
//   sha512: >- …
// ============================================================

// 官方桌面端发布描述（解析失败时 isValid()=false）
struct DshDesktopRelease
{
    QString version;        // "0.2.2-rc.5"
    QString url;            // 安装包直链
    qint64 size = 0;        // 字节数
    QString sha512Base64;   // 整包 SHA-512（base64，与 feed 原文一致）
    bool isValid() const
    {
        return !version.isEmpty() && !url.isEmpty() && size > 0
               && !sha512Base64.isEmpty();
    }
};

// YAML 子集解析：先展开折叠标量（`key: >-` 后缩进更深的续行并为单词行），
// 再按行取值。只依赖本 feed 的稳定结构，不追求通用 YAML。
inline DshDesktopRelease parseStableFeedYaml(const QString &text)
{
    DshDesktopRelease out;
    const auto leadingSpaces = [](const QString &l) {
        int n = 0;
        while (n < l.size() && l.at(n) == QLatin1Char(' '))
            ++n;
        return n;
    };
    // 折叠标量展开：以 >-/>/|-/| 结尾的行，把缩进更深的续行并入本行。
    // 内容缩进以第一条非空续行为锚（如 files 条目的 url 内容在 6 空格），
    // 同级键（size:/sha512:，缩进 4）小于锚自然终止，不会被吞进标量
    QStringList lines;
    const QList<QString> raw = text.split(QLatin1Char('\n'));
    for (int i = 0; i < raw.size(); ++i) {
        QString l = raw.at(i);
        l.remove(QLatin1Char('\r'));
        const QString rt = l.trimmed();
        const bool folded = rt.endsWith(QStringLiteral(">-"))
                            || rt.endsWith(QStringLiteral("|-"))
                            || rt.endsWith(QStringLiteral(">"))
                            || rt.endsWith(QStringLiteral("|"));
        if (!folded) {
            lines.append(l);
            continue;
        }
        const int indent = leadingSpaces(l);
        QString joined = rt.left(rt.size() - (rt.endsWith(QStringLiteral(">-"))
                                                  || rt.endsWith(QStringLiteral("|-"))
                                              ? 2
                                              : 1))
                             .trimmed();
        int contentIndent = -1;
        while (i + 1 < raw.size()) {
            QString nxt = raw.at(i + 1);
            nxt.remove(QLatin1Char('\r'));
            if (nxt.trimmed().isEmpty())
                break;
            const int ni = leadingSpaces(nxt);
            if (contentIndent < 0)
                contentIndent = ni;
            if (ni < contentIndent)
                break;
            joined += QLatin1Char(' ') + nxt.trimmed();
            ++i;
        }
        lines.append(joined);
    }
    // 按行取值（键行可能有缩进，匹配前先去空白）：files 条目在前，
    // 顶层 path/sha512 兜底
    const auto valueAfter = [](const QStringList &ls, const QString &key) {
        for (const QString &s : ls) {
            const QString t = s.trimmed();
            if (t.startsWith(key))
                return t.mid(key.size()).trimmed();
        }
        return QString();
    };
    out.version = valueAfter(lines, QStringLiteral("version:"));
    for (const QString &s : lines) {
        if (s.contains(QStringLiteral("- url:"))) {
            out.url = s.mid(s.indexOf(QStringLiteral("- url:")) + 6).trimmed();
            break;
        }
    }
    if (out.url.isEmpty())
        out.url = valueAfter(lines, QStringLiteral("path:"));
    const QString sizeStr = valueAfter(lines, QStringLiteral("size:"));
    out.size = sizeStr.toLongLong();
    out.sha512Base64 = valueAfter(lines, QStringLiteral("sha512:"));
    return out;
}

// 断点续传响应判定（下载 finished 时按 HTTP 状态分类）
enum class ResumeVerdict
{
    Append,              // 206：继续写盘（续传成功）
    FullBodyRestart,     // 200：服务器忽略 Range，回包是完整内容——清零重来
    RangeInvalidRestart  // 其余（416 等）：.part 已失效——删除后整包重下
};

inline ResumeVerdict resumeVerdict(int statusCode)
{
    if (statusCode == 206)
        return ResumeVerdict::Append;
    if (statusCode == 200)
        return ResumeVerdict::FullBodyRestart;
    return ResumeVerdict::RangeInvalidRestart;
}

// 摘要比对：base64 解码后与实际 SHA-512 逐字节等值（长度不等直接假）
inline bool verifySha512Base64(const QByteArray &digest,
                               const QString &expectedBase64)
{
    const QByteArray expected = QByteArray::fromBase64(expectedBase64.toLatin1());
    return !expected.isEmpty() && expected.size() == digest.size()
           && expected == digest;
}

// 桌面端安装位（electron-builder NSIS per-user 默认：
// %LOCALAPPDATA%\Programs\DeepSeek Harness\）；DshModule 与安装服务共用口径
inline QString dshDesktopExePath(const QString &genericDataLocation)
{
    return genericDataLocation
           + QStringLiteral("/Programs/DeepSeek Harness/DeepSeek Harness.exe");
}

// ============================================================
// DshDesktopSetupService（T-083）：官方桌面端安装编排（全自动免确认）。
//
// 流程：GET stable feed（重试 3 次）→ 解析出直链/大小/SHA-512 →
// 断点续传下载到 <AppLocalData>/dsh-setup/installer.part（网络中断自动
// 续传重试 3 次；用户取消保留 .part）→ SHA-512 整包校验（QThreadPool
// 工作线程，GUI 线程红线）→ 改名为安装包缓存 → NSIS /S 静默安装
// （per-user 无需提权，等待退出，15 分钟看门狗）→ 校验安装位 exe 存在 →
// 启动桌面端 → 清理缓存。任何一步失败 failed(reason) 落 Failed，
// start() 可从头重入（.part 续传）。
//
// 网络全程 QNetworkAccessManager 异步（UpdateDownloader 同款，GUI 线程
// 无阻塞）；readyRead 分片写盘量小（网络回包粒度），UpdateDownloader
// 先例；整包哈希读盘重活在工作线程。安装等待 QProcess 异步 +
// finished 回调（DshUpdateService 先例）。
// ============================================================
class DshDesktopSetupService : public QObject
{
    Q_OBJECT
public:
    enum class Phase
    {
        Idle,        // 未开始（ensureShown 首次即 start）
        Checking,    // 获取版本信息
        Downloading, // 下载（含续传等待重试）
        Verifying,   // SHA-512 校验（工作线程）
        Installing,  // 静默安装中
        Launching,   // 启动桌面端
        Done,        // 全部完成（桌面端已启动）
        Failed,      // 失败（failed(reason)，start() 可重入）
        Cancelled    // 用户取消（.part 保留，start() 续传）
    };
    Q_ENUM(Phase)

    explicit DshDesktopSetupService(QObject *parent = nullptr);

    void setTargetExe(const QString &exe); // 安装位 exe（启动与成功判定）
    void start();                          // 全流程入口（在途时忽略）
    void cancel();                         // 取消下载/查源（保留 .part）
    void launchDesktop();                  // 启动/前置桌面端（独立可用）

    Phase phase() const { return m_phase; }
    QString releaseVersion() const { return m_release.version; }
    QString releaseUrl() const { return m_release.url; } // 浏览器兜底下载
    QString cachedInstallerPath() const; // 已下载完的安装包（手动安装用）

    static QString feedUrl();

signals:
    void phaseChanged(DshDesktopSetupService::Phase phase, const QString &detail);
    void downloadProgress(qint64 received, qint64 total); // 含续传前缀
    void failed(const QString &reason);
    void done();

private:
    void setPhase(Phase p, const QString &detail = QString());
    void fail(const QString &reason);
    void fetchFeed();
    void onFeedFinished();
    void startOrResumeDownload();
    void onDownloadFinished();
    void handleDownloadFailure(const QString &reason);
    void beginVerify();
    void onVerified(bool ok, const QString &error);
    void startInstall();
    void onInstallFinished(int exitCode, QProcess::ExitStatus st);
    QString setupDir() const;
    QString partPath() const;
    QString installerPath() const;

    QNetworkAccessManager *m_nam = nullptr;
    QNetworkReply *m_feedReply = nullptr;
    QNetworkReply *m_dlReply = nullptr;
    QProcess *m_installer = nullptr;
    QTimer *m_stall = nullptr; // 下载停滞看门狗（20s 无进度 → abort 走续传重试）
    QFile m_partFile;
    QString m_targetExe;
    QString m_verifyPath;
    DshDesktopRelease m_release;
    Phase m_phase = Phase::Idle;
    qint64 m_resumedBytes = 0; // 续传前缀（进度合成用）
    int m_feedRetries = 0;
    int m_downloadRetries = 0;
    bool m_userCancelled = false;
};

} // namespace goodybox
