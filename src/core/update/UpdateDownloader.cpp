#include "UpdateDownloader.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

#include "core/settings/Settings.h"

namespace goodybox {

namespace {
constexpr int kTimeoutMs = 600000; // 安装包 ~60MB，10 分钟上限
} // namespace

bool UpdateDownloader::canAutoInstall()
{
    // Inno 安装形态 exe 旁必有卸载器；开发树（build/Release）没有——
    // 自更新会直接覆盖源码树构建产物，必须门控
    return QFileInfo::exists(QCoreApplication::applicationDirPath()
                             + QStringLiteral("/unins000.exe"));
}

// ---- 下载收尾判定（抽纯，单测直测）----

// finished 处理器网络错误分支抽纯：本函数无副作用，调用方按原 NoError 门卫
// 进入本分支后取文案。映射与原内联实现逐条一致：NoError 无文案；其余错误码
// 统一「下载失败：<errorString>」
QString UpdateDownloader::downloadFailureMessage(int errorCode, const QString &errorString)
{
    if (errorCode == QNetworkReply::NoError)
        return QString();
    return QStringLiteral("下载失败：%1").arg(errorString);
}

// finished 处理器残包分支抽纯：<5MB 视为残包拒装。阈值即原 kMinInstallerBytes
//（原常量随分支搬入本函数），调用方按原门卫进入本分支后清残留、发失败
bool UpdateDownloader::isIncompleteInstaller(qint64 installerBytes)
{
    constexpr qint64 kMinInstallerBytes = 5 * 1024 * 1024; // <5MB 视为残包拒装
    return installerBytes < kMinInstallerBytes;
}

UpdateDownloader::UpdateDownloader(QObject *parent)
    : QObject(parent)
{
}

void UpdateDownloader::downloadAndInstall(const QString &installerUrl)
{
    if (!m_nam)
        m_nam = new QNetworkAccessManager(this);
    if (m_reply) // 下载中重入保护
        return;
    QNetworkRequest req{QUrl(installerUrl)};
    req.setTransferTimeout(kTimeoutMs);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    // 私有仓凭据：与 UpdateChecker 同源（ini update/githubToken，空=匿名）。
    // installerUrl 现为 API 资产端点：octet-stream Accept 使端点回二进制而非
    // 元数据 JSON，302 落 S3 预签名 URL 后凭据由查询串携带，无需跨跳透传
    const QString token = Settings::instance().updateGithubToken().trimmed();
    if (!token.isEmpty())
        req.setRawHeader(QByteArrayLiteral("Authorization"),
                         QByteArrayLiteral("Bearer ") + token.toUtf8());
    req.setRawHeader(QByteArrayLiteral("Accept"),
                     QByteArrayLiteral("application/octet-stream"));
    m_tempPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                 + QStringLiteral("/GoodyBox-Setup-update.exe");
    m_downloadFile.setFileName(m_tempPath);
    if (!m_downloadFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit failed(QStringLiteral("临时文件创建失败：%1").arg(m_tempPath));
        return;
    }
    m_reply = m_nam->get(req);
    connect(m_reply, &QNetworkReply::downloadProgress, this,
            &UpdateDownloader::downloadProgress);
    // 增量写盘（安装包大，不整段驻留内存）
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        m_downloadFile.write(m_reply->readAll());
    });
    connect(m_reply, &QNetworkReply::finished, this, [this] {
        QNetworkReply *r = m_reply;
        m_reply = nullptr;
        r->deleteLater();
        m_downloadFile.close();
        const QString path = m_tempPath;
        m_tempPath.clear();
        const auto cleanup = [path] { QFile::remove(path); };
        if (r->error() != QNetworkReply::NoError) {
            cleanup();
            emit failed(downloadFailureMessage(r->error(), r->errorString()));
            return;
        }
        if (isIncompleteInstaller(QFileInfo(path).size())) {
            cleanup();
            emit failed(QStringLiteral("下载的安装包不完整，已取消自动安装"));
            return;
        }
        // Inno 静默装：等当前进程退出释放锁 → 覆盖安装 → RESTARTAPPLICATIONS
        // 自动重启 GoodyBox（主程序退出由 installerLaunched 接线侧负责）
        const bool ok = QProcess::startDetached(
            QStandardPaths::findExecutable(QStringLiteral("cmd.exe")),
            { QStringLiteral("/c"), QStringLiteral("start"), QStringLiteral(""),
              QDir::toNativeSeparators(path),
              QStringLiteral("/SILENT"), QStringLiteral("/CLOSEAPPLICATIONS"),
              QStringLiteral("/RESTARTAPPLICATIONS") });
        if (!ok) {
            cleanup();
            emit failed(QStringLiteral("安装器启动失败"));
            return;
        }
        emit installerLaunched(path);
    });
}

} // namespace goodybox
