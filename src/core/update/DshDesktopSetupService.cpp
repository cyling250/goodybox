#include "DshDesktopSetupService.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QProcess>
#include "core/paths/Paths.h"
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

namespace poptools {

namespace {
constexpr int kFeedTimeoutMs = 15000;
constexpr int kDownloadTimeoutMs = 30 * 60 * 1000; // 286MB 慢链路兜底
constexpr int kStallTimeoutMs = 20000;             // 20s 无进度即断开续传重试
constexpr int kInstallTimeoutMs = 15 * 60 * 1000;  // 安装看门狗
constexpr int kMaxRetries = 3;                     // 查源/下载各自的重试预算
constexpr int kRetryBackoffMs = 2000;
constexpr qint64 kMinInstallerBytes = 5 * 1024 * 1024; // <5MB 视为残包拒装

// 报告给上层失败文案时只留核心原因（QNR errorString 常带 "Error ..." 前缀）。
// 注意 .arg 的第二参必须显式 QString::number：直接传 int 会重载到
// arg(const QString&, int fieldWidth)（字段宽度！），%2 原样留在文案里
QString networkErrorText(QNetworkReply *r)
{
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status > 0)
        return QStringLiteral("%1（HTTP %2）")
            .arg(r->errorString(), QString::number(status));
    return r->errorString(); // 非 HTTP 层错误（连接/取消等）无状态码可附
}

// 整包 SHA-512 校验：流式读盘（工作线程调用；QIODevice 重载内部同样分块，
// 显式分块便于将来换 worker 池时复用同一段实现）
bool verifyFileSha512Base64(const QString &path, const QString &expectedBase64,
                            QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("无法打开 %1").arg(path);
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha512);
    char buf[64 * 1024];
    qint64 n = 0;
    while ((n = f.read(buf, sizeof(buf))) > 0)
        hash.addData(buf, n);
    if (n < 0) {
        if (error)
            *error = QStringLiteral("读文件失败 %1").arg(path);
        return false;
    }
    return verifySha512Base64(hash.result(), expectedBase64);
}
} // namespace

QString DshDesktopSetupService::feedUrl()
{
    return QStringLiteral("https://download.deepseek.com/dsh-desk/feeds/win-x64/stable.yml");
}

DshDesktopSetupService::DshDesktopSetupService(QObject *parent)
    : QObject(parent)
{
    // 停滞看门狗：连接半死（隧道静默掉线等）时无错误无数据，transferTimeout
    // 兜底太慢——20s 无进度主动 abort，走 finished → 续传重试
    m_stall = new QTimer(this);
    m_stall->setInterval(kStallTimeoutMs);
    connect(m_stall, &QTimer::timeout, this, [this] {
        if (m_phase == Phase::Downloading && m_dlReply)
            m_dlReply->abort();
    });
}

void DshDesktopSetupService::setTargetExe(const QString &exe)
{
    m_targetExe = exe;
}

QString DshDesktopSetupService::setupDir() const
{
    return Paths::dshSetupDir();
}

QString DshDesktopSetupService::partPath() const
{
    return setupDir() + QStringLiteral("/installer.part");
}

QString DshDesktopSetupService::installerPath() const
{
    const QString name = QUrl(m_release.url).fileName();
    return setupDir() + QLatin1Char('/')
           + (name.isEmpty() ? QStringLiteral("dsh-desktop-installer.exe")
                             : name);
}

QString DshDesktopSetupService::cachedInstallerPath() const
{
    const QString p = installerPath();
    return QFileInfo::exists(p) ? p : QString();
}

void DshDesktopSetupService::setPhase(Phase p, const QString &detail)
{
    if (m_phase == p)
        return;
    // 停滞看门狗只伴 Downloading：进入启动，离开（取消/校验/失败）停表
    if (p == Phase::Downloading)
        m_stall->start();
    else if (m_phase == Phase::Downloading)
        m_stall->stop();
    m_phase = p;
    emit phaseChanged(p, detail);
}

void DshDesktopSetupService::fail(const QString &reason)
{
    m_feedRetries = 0;
    m_downloadRetries = 0;
    m_userCancelled = false;
    setPhase(Phase::Failed, reason);
    emit failed(reason);
}

void DshDesktopSetupService::start()
{
    if (m_phase == Phase::Checking || m_phase == Phase::Downloading
        || m_phase == Phase::Verifying || m_phase == Phase::Installing
        || m_phase == Phase::Launching)
        return; // 在途保护：向导重入/唤起叠加时直接忽略
    m_feedRetries = 0;
    m_downloadRetries = 0;
    m_userCancelled = false;
    fetchFeed();
}

void DshDesktopSetupService::cancel()
{
    if (m_phase != Phase::Checking && m_phase != Phase::Downloading)
        return;
    m_userCancelled = true;
    if (m_feedReply) {
        m_feedReply->abort(); // finished 回调按 m_userCancelled 落 Cancelled
    } else if (m_dlReply) {
        m_dlReply->abort();
    } else {
        setPhase(Phase::Cancelled, QStringLiteral("已取消"));
        m_userCancelled = false;
    }
}

// ---- 1) 官方 stable feed（查源） ----

void DshDesktopSetupService::fetchFeed()
{
    if (!m_nam) {
        m_nam = new QNetworkAccessManager(this);
        // 官方源是国内 CDN（download.deepseek.com，AGENTS.md 出网纪律：国内直连）。
        // QNAM 默认跟随系统代理会把大文件传输塞进境外隧道——真机实测 2.4MB 后
        // 长期停滞，显式直连
        m_nam->setProxy(QNetworkProxy::NoProxy);
    }
    setPhase(Phase::Checking, QStringLiteral("正在获取官方版本信息…"));
    QNetworkRequest req{QUrl(feedUrl())};
    req.setTransferTimeout(kFeedTimeoutMs);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    m_feedReply = m_nam->get(req);
    connect(m_feedReply, &QNetworkReply::finished, this,
            &DshDesktopSetupService::onFeedFinished);
}

void DshDesktopSetupService::onFeedFinished()
{
    QNetworkReply *r = m_feedReply;
    m_feedReply = nullptr;
    r->deleteLater();
    if (m_phase != Phase::Checking)
        return; // 已取消/重入
    if (m_userCancelled) {
        m_userCancelled = false;
        setPhase(Phase::Cancelled, QStringLiteral("已取消"));
        return;
    }
    const auto retry = [this](const QString &why) {
        ++m_feedRetries;
        if (m_feedRetries >= kMaxRetries) {
            fail(QStringLiteral("无法获取官方版本信息：%1").arg(why));
            return;
        }
        QTimer::singleShot(kRetryBackoffMs, this,
                           [this] { if (m_phase == Phase::Checking) fetchFeed(); });
    };
    if (r->error() != QNetworkReply::NoError) {
        retry(networkErrorText(r));
        return;
    }
    const DshDesktopRelease rel =
        parseStableFeedYaml(QString::fromUtf8(r->readAll()));
    if (!rel.isValid()) {
        retry(QStringLiteral("官方版本信息解析失败"));
        return;
    }
    m_release = rel;
    // 下载中途桌面端已被（人工/他程序）装好 → 直接跳启动
    if (!m_targetExe.isEmpty() && QFileInfo::exists(m_targetExe)) {
        setPhase(Phase::Launching, QStringLiteral("正在启动…"));
        launchDesktop();
        return;
    }
    startOrResumeDownload();
}

// ---- 2) 断点续传下载 ----

void DshDesktopSetupService::startOrResumeDownload()
{
    QDir().mkpath(setupDir());
    // 上次已下完但没走到安装（校验后中断）→ 直接校验
    if (QFileInfo::exists(installerPath())
        && QFileInfo(installerPath()).size() == m_release.size) {
        m_verifyPath = installerPath();
        beginVerify();
        return;
    }
    qint64 resume = 0;
    const QFileInfo partInfo(partPath());
    if (partInfo.exists()) {
        resume = partInfo.size();
        if (resume > m_release.size) { // 残包超长：直接废弃
            QFile::remove(partPath());
            resume = 0;
        }
        // .part 已达整包大小（上次传输收尾抛错但字节已齐）→ 直接进校验，
        // 不再发满尺寸 Range（会被 416 拒绝，白耗重试预算）；坏包由校验拦
        if (m_release.size > 0 && resume == m_release.size) {
            m_verifyPath = partPath();
            beginVerify();
            return;
        }
    }
    m_partFile.setFileName(partPath());
    if (!m_partFile.open(resume > 0 ? QIODevice::Append
                                    : QIODevice::WriteOnly | QIODevice::Truncate)) {
        fail(QStringLiteral("安装包缓存文件创建失败：%1").arg(partPath()));
        return;
    }
    m_resumedBytes = resume;
    QNetworkRequest req{QUrl(m_release.url)};
    req.setTransferTimeout(kDownloadTimeoutMs);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    // 大文件单流走 HTTP/1.1：COS 的 h2 连接收尾曾在整包完成的瞬间抛传输错
    //（字节已齐仍判失败，实锤 2026-11-30），禁用 h2 协商换一条稳路径
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    if (resume > 0)
        req.setRawHeader(QByteArrayLiteral("Range"),
                         "bytes=" + QByteArray::number(resume) + QByteArrayLiteral("-"));
    setPhase(Phase::Downloading,
             resume > 0 ? QStringLiteral("断点续传…")
                        : QStringLiteral("开始下载…"));
    m_dlReply = m_nam->get(req);
    m_stall->start(); // 续传重试的新连接重置停滞计时（setPhase 对同相位早退）
    connect(m_dlReply, &QNetworkReply::downloadProgress, this,
            [this](qint64 received, qint64 total) {
                if (m_phase == Phase::Downloading) {
                    m_stall->start(); // 有数据即喂狗
                    emit downloadProgress(m_resumedBytes + received,
                                          m_release.size > 0 ? m_release.size
                                                             : m_resumedBytes + total);
                }
            });
    // 增量写盘（网络回包粒度小，UpdateDownloader 先例；GUI 线程可承受）
    connect(m_dlReply, &QNetworkReply::readyRead, this, [this] {
        if (m_phase == Phase::Downloading && m_partFile.isOpen())
            m_partFile.write(m_dlReply->readAll());
    });
    connect(m_dlReply, &QNetworkReply::finished, this,
            &DshDesktopSetupService::onDownloadFinished);
}

void DshDesktopSetupService::onDownloadFinished()
{
    QNetworkReply *r = m_dlReply;
    m_dlReply = nullptr;
    r->deleteLater();
    if (m_phase != Phase::Downloading)
        return; // 已取消/重入
    m_partFile.close();
    const int status =
        r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (r->error() != QNetworkReply::NoError) {
        if (m_userCancelled) {
            m_userCancelled = false;
            setPhase(Phase::Cancelled, QStringLiteral("已取消（已保留断点）"));
            return;
        }
        // 传输层报错但字节已齐（收尾竞态：连接在最后一段后提前断开）——
        // 以落盘字节为准直接进校验，校验不过自然拦住坏包
        if (m_release.size > 0 && QFileInfo(partPath()).size() == m_release.size) {
            qWarning("DshSetup: 传输层报错（%s）但字节已齐，按完成处理进校验",
                     qUtf8Printable(r->errorString()));
            m_verifyPath = partPath();
            beginVerify();
            return;
        }
        handleDownloadFailure(networkErrorText(r));
        return;
    }
    switch (resumeVerdict(status)) {
    case ResumeVerdict::Append:
        break; // 正常整包/续传完成，走大小核对
    case ResumeVerdict::FullBodyRestart:
        // 服务器忽略 Range：本次追加进去的是完整内容，与断点前缀混叠成坏包
        handleDownloadFailure(QStringLiteral("下载源不支持断点续传"));
        return;
    case ResumeVerdict::RangeInvalidRestart:
        handleDownloadFailure(QStringLiteral("断点失效（HTTP %1）").arg(status));
        return;
    }
    const qint64 got = QFileInfo(partPath()).size();
    if (got != m_release.size || got < kMinInstallerBytes) {
        handleDownloadFailure(QStringLiteral("下载不完整（%1/%2 字节）")
                                  .arg(got).arg(m_release.size));
        return;
    }
    m_verifyPath = partPath();
    beginVerify();
}

void DshDesktopSetupService::handleDownloadFailure(const QString &reason)
{
    ++m_downloadRetries;
    if (m_downloadRetries >= kMaxRetries) {
        fail(QStringLiteral("下载失败：%1").arg(reason));
        return;
    }
    // 续传重试：.part 保持现状（Append 打开时按现存大小发 Range）
    QTimer::singleShot(kRetryBackoffMs, this, [this] {
        if (m_phase == Phase::Downloading)
            startOrResumeDownload();
    });
}

// ---- 3) 整包校验（工作线程；GUI 线程红线：286MB 读盘不入主线程） ----

void DshDesktopSetupService::beginVerify()
{
    setPhase(Phase::Verifying, QStringLiteral("正在校验安装包…"));
    const QString path = m_verifyPath;
    const QString expected = m_release.sha512Base64;
    QPointer<DshDesktopSetupService> guard(this);
    QThreadPool::globalInstance()->start([guard, path, expected] {
        QString error;
        const bool ok = verifyFileSha512Base64(path, expected, &error);
        if (!guard)
            return;
        // invokeMethod(context)：本对象若已销毁，排队事件随对象一起丢弃
        QMetaObject::invokeMethod(
            guard.data(), [guard, ok, error] { if (guard) guard->onVerified(ok, error); },
            Qt::QueuedConnection);
    });
}

void DshDesktopSetupService::onVerified(bool ok, const QString &error)
{
    if (m_phase != Phase::Verifying)
        return;
    if (!ok) {
        QFile::remove(partPath());
        QFile::remove(installerPath());
        fail(QStringLiteral("安装包校验失败（%1），已删除下载文件").arg(error));
        return;
    }
    // 校验通过的 .part 落位为安装包缓存（断点文件使命结束）
    if (m_verifyPath == partPath()) {
        QFile::remove(installerPath());
        if (!QFile::rename(partPath(), installerPath())) {
            fail(QStringLiteral("安装包落位失败：%1").arg(partPath()));
            return;
        }
    }
    startInstall();
}

// ---- 4) 静默安装（NSIS /S，per-user 无提权） ----

void DshDesktopSetupService::startInstall()
{
    setPhase(Phase::Installing, QStringLiteral("正在安装…"));
    if (m_installer) // 上次失败残留（errorOccurred 后 finished 不再发）
        m_installer->deleteLater();
    m_installer = new QProcess(this);
    m_installer->setProgram(installerPath());
    m_installer->setArguments({QStringLiteral("/S")});
    connect(m_installer, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError) {
                if (m_phase != Phase::Installing)
                    return;
                fail(QStringLiteral("安装程序无法启动：%1").arg(installerPath()));
            });
    connect(m_installer, &QProcess::finished, this,
            &DshDesktopSetupService::onInstallFinished);
    m_installer->start();
    QTimer::singleShot(kInstallTimeoutMs, this, [this] {
        if (m_phase != Phase::Installing || !m_installer)
            return;
        m_installer->kill();
        fail(QStringLiteral("安装超时（超过 15 分钟未完成）"));
    });
}

void DshDesktopSetupService::onInstallFinished(int exitCode,
                                               QProcess::ExitStatus st)
{
    m_installer->deleteLater();
    m_installer = nullptr;
    if (m_phase != Phase::Installing)
        return;
    if (st != QProcess::NormalExit)
        exitCode = -1;
    if (!QFileInfo::exists(m_targetExe)) {
        fail(QStringLiteral("安装程序已退出（码 %1），但未检测到桌面端——可能安装被"
                           "安全软件拦截，可点「手动安装」重试").arg(exitCode));
        return;
    }
    // 安装成功：缓存清理（.part 理论上已改名消失）
    QFile::remove(partPath());
    QFile::remove(installerPath());
    setPhase(Phase::Launching, QStringLiteral("正在启动…"));
    launchDesktop();
}

// ---- 5) 启动桌面端 ----

void DshDesktopSetupService::launchDesktop()
{
    if (m_targetExe.isEmpty()
        || !QProcess::startDetached(m_targetExe, {})) {
        fail(QStringLiteral("桌面端启动失败：\n%1").arg(m_targetExe));
        return;
    }
    setPhase(Phase::Done, QStringLiteral("安装完成，已启动 DeepSeek Harness"));
    emit done();
}

} // namespace poptools
