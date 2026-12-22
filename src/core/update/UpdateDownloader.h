#pragma once

#include <QFile>
#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;

namespace goodybox {

// ============================================================
// UpdateDownloader（T-077）：GoodyBox 安装包下载 + 静默安装。
//
// 流程：browser_download_url 下载 GoodyBox-Setup-*.exe 到 %TEMP%（增量
// 写盘，readyRead 流式）→ 校验大小 → 启动 Inno /SILENT
// /CLOSEAPPLICATIONS /RESTARTAPPLICATIONS（安装器等当前进程退出后覆盖
// 安装并自动重启 GoodyBox）→ installerLaunched 信号（接线侧退出主程序）。
//
// 安装形态门控：applicationDirPath 无 unins000.exe = 开发树形态
//（build/Release），自更新会破坏源码树产物 → canAutoInstall()=false，
// 上层只提示跳转下载页。下载异步（QNetworkAccessManager，进度 MB/总量）；
// 失败清理残留临时文件。
// ============================================================
class UpdateDownloader : public QObject
{
    Q_OBJECT
public:
    explicit UpdateDownloader(QObject *parent = nullptr);

    static bool canAutoInstall(); // exe 同目录有 Inno 卸载器 = 安装器形态
    static bool canAutoApplyUrl(const QString &installerUrl); // 支持 Inno .exe 或可写目录下的便携 .zip 热更新

    // 网络错误 → 用户文案映射（finished 处理器抽纯，单测直测）：NoError →
    // 空串（无失败）；其余错误码统一「下载失败：<errorString>」
    static QString downloadFailureMessage(int errorCode, const QString &errorString);

    // 安装包完整性判定（finished 处理器抽纯，单测直测）：<5MB 视为残包拒装，
    // 临时文件整包删除、下次下载全量重来（本下载器无断点续传，残包不可续）
    static bool isIncompleteInstaller(qint64 installerBytes);
    static bool isIncompletePackage(qint64 bytes, bool isZip);

    void downloadAndInstall(const QString &installerUrl);

signals:
    void downloadProgress(qint64 received, qint64 total);
    void installerLaunched(const QString &path); // 安装器已启动（接线侧应退出主程序）
    void failed(const QString &reason);

private:
    QNetworkAccessManager *m_nam = nullptr;
    QNetworkReply *m_reply = nullptr;
    QFile m_downloadFile;
    QString m_tempPath;
};

} // namespace goodybox
