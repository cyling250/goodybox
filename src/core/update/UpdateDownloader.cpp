#include "UpdateDownloader.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QStandardPaths>
#include <QUrl>

#include "core/paths/Paths.h"
#include "core/settings/Settings.h"

namespace goodybox {

namespace {
constexpr int kTimeoutMs = 600000; // 安装包 ~60MB，10 分钟上限

QString normalizedSyncBaseUrl()
{
    QString url = Settings::instance().syncServerUrl().trimmed();
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    return url;
}

bool verifyFileSha256(const QString &filePath, const QString &expectedHex)
{
    const QString expected = expectedHex.trimmed().toLower();
    if (expected.isEmpty())
        return true;
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f))
        return false;
    return QString::fromLatin1(hash.result().toHex()) == expected;
}
} // namespace

bool UpdateDownloader::canAutoInstall()
{
    // Inno 安装形态 exe 旁必有卸载器；开发树（build/Release）没有——
    // 自更新会直接覆盖源码树构建产物，必须门控
    return QFileInfo::exists(QCoreApplication::applicationDirPath()
                             + QStringLiteral("/unins000.exe"));
}

bool UpdateDownloader::canAutoApplyUrl(const QString &installerUrl)
{
    if (installerUrl.isEmpty())
        return false;
    if (installerUrl.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)) {
        const QFileInfo dirInfo(QCoreApplication::applicationDirPath());
        return dirInfo.isDir() && dirInfo.isWritable();
    }
    return canAutoInstall();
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

bool UpdateDownloader::isIncompletePackage(qint64 bytes, bool isZip)
{
    if (!isZip)
        return isIncompleteInstaller(bytes);
    constexpr qint64 kMinZipBytes = 256 * 1024; // 便携增量热更新包至少 256KB
    return bytes < kMinZipBytes;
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

    const QString syncBase = normalizedSyncBaseUrl();
    const bool fromSelfHosted =
        !syncBase.isEmpty() && installerUrl.startsWith(syncBase, Qt::CaseInsensitive);
    if (fromSelfHosted) {
        const QString syncToken = Settings::instance().syncToken().trimmed();
        if (!syncToken.isEmpty())
            req.setRawHeader(QByteArrayLiteral("Authorization"),
                             QByteArrayLiteral("Bearer ") + syncToken.toUtf8());
        QString caPath = Settings::instance().syncCaCertPath().trimmed();
        if (caPath.isEmpty())
            caPath = Paths::syncDir() + QStringLiteral("/ca.crt");
        const QList<QSslCertificate> cas = QSslCertificate::fromPath(caPath, QSsl::Pem);
        if (!cas.isEmpty()) {
            QSslConfiguration cfg = req.sslConfiguration();
            cfg.setCaCertificates(cas);
            req.setSslConfiguration(cfg);
        }
    } else {
        // 私有仓凭据：与 UpdateChecker 同源（ini update/githubToken，空=匿名）。
        // installerUrl 现为 API 资产端点：octet-stream Accept 使端点回二进制而非
        // 元数据 JSON，302 落 S3 预签名 URL 后凭据由查询串携带，无需跨跳透传
        const QString token = Settings::instance().updateGithubToken().trimmed();
        if (!token.isEmpty())
            req.setRawHeader(QByteArrayLiteral("Authorization"),
                             QByteArrayLiteral("Bearer ") + token.toUtf8());
    }
    req.setRawHeader(QByteArrayLiteral("Accept"),
                     QByteArrayLiteral("application/octet-stream"));
    const bool isZip = installerUrl.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive);
    m_tempPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                 + (isZip ? QStringLiteral("/GoodyBox-Update.zip")
                          : QStringLiteral("/GoodyBox-Setup-update.exe"));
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
    connect(m_reply, &QNetworkReply::finished, this, [this, isZip] {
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
        if (isIncompletePackage(QFileInfo(path).size(), isZip)) {
            cleanup();
            emit failed(QStringLiteral("下载的更新包不完整，已取消自动更新"));
            return;
        }
        const QString expectedSha =
            QString::fromLatin1(r->rawHeader(QByteArrayLiteral("X-Update-SHA256"))).trimmed();
        if (!verifyFileSha256(path, expectedSha)) {
            cleanup();
            emit failed(QStringLiteral("更新包 SHA-256 校验失败，已取消自动更新"));
            return;
        }
        if (isZip) {
            // 便携式 zip 原子热更新：独立 PowerShell 助手等待主进程退出 →
            // 解压替换（处理被 Explorer 锁定的 Hook DLL 改名规避）→ 重启新版 → 清理临时目录
            const QString appDir = QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
            const QString exePath = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
            const QString zipNative = QDir::toNativeSeparators(path);
            const QString scriptPath =
                QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                + QStringLiteral("/goodybox-apply-update.ps1");
            const qint64 pid = QCoreApplication::applicationPid();
            const QString psBody = QStringLiteral(
                "param([int]$TargetPid, [string]$ZipPath, [string]$AppDir, [string]$ExePath)\n"
                "$ErrorActionPreference = 'SilentlyContinue'\n"
                "for ($i = 0; $i -lt 60; $i++) {\n"
                "  if (-not (Get-Process -Id $TargetPid -ErrorAction SilentlyContinue)) { break }\n"
                "  Start-Sleep -Milliseconds 500\n"
                "}\n"
                "$stage = Join-Path $env:TEMP ('goodybox-stage-' + [Guid]::NewGuid().ToString('N').Substring(0,8))\n"
                "try {\n"
                "  Expand-Archive -Path $ZipPath -DestinationPath $stage -Force\n"
                "  Get-ChildItem -Path $stage -Recurse -File | ForEach-Object {\n"
                "    $rel = $_.FullName.Substring($stage.Length).TrimStart('\\','/')\n"
                "    $dst = Join-Path $AppDir $rel\n"
                "    $dstDir = Split-Path -Parent $dst\n"
                "    if (-not (Test-Path $dstDir)) { New-Item -ItemType Directory -Force -Path $dstDir | Out-Null }\n"
                "    try {\n"
                "      Copy-Item -Path $_.FullName -Destination $dst -Force -ErrorAction Stop\n"
                "    } catch {\n"
                "      if (Test-Path $dst) {\n"
                "        $old = $dst + '.old.' + [DateTimeOffset]::UtcNow.ToUnixTimeSeconds()\n"
                "        Move-Item -Path $dst -Destination $old -Force -ErrorAction SilentlyContinue\n"
                "        Copy-Item -Path $_.FullName -Destination $dst -Force -ErrorAction SilentlyContinue\n"
                "      }\n"
                "    }\n"
                "  }\n"
                "} finally {\n"
                "  Remove-Item -Path $stage -Recurse -Force -ErrorAction SilentlyContinue\n"
                "  Remove-Item -Path $ZipPath -Force -ErrorAction SilentlyContinue\n"
                "}\n"
                "if (Test-Path $ExePath) { Start-Process -FilePath $ExePath -WorkingDirectory $AppDir }\n"
                "Remove-Item -Path $MyInvocation.MyCommand.Path -Force -ErrorAction SilentlyContinue\n");
            QFile sf(scriptPath);
            if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                cleanup();
                emit failed(QStringLiteral("热更新脚本写入失败"));
                return;
            }
            sf.write(psBody.toUtf8());
            sf.close();
            const bool ok = QProcess::startDetached(
                QStringLiteral("powershell.exe"),
                { QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"),
                  QStringLiteral("Bypass"), QStringLiteral("-WindowStyle"),
                  QStringLiteral("Hidden"), QStringLiteral("-File"),
                  QDir::toNativeSeparators(scriptPath),
                  QString::number(pid), zipNative, appDir, exePath });
            if (!ok) {
                QFile::remove(scriptPath);
                cleanup();
                emit failed(QStringLiteral("热更新应用进程启动失败"));
                return;
            }
            emit installerLaunched(path);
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
