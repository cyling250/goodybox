#include "DshSetupWizard.h"

#include "ui/ThemeColors.h" // systemSchemeDark
#include "ui/theming/FluentTheme.h"

#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QLabel>
#include <QPointer>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace poptools {

namespace {
// 官方固定下载位（feed 尚未取到时「手动安装」的浏览器兜底，国内直连）
constexpr char kOfficialDownloadUrl[] =
    "https://download.deepseek.com/desktop/dsh-latest-windows-x64.exe";
constexpr int kWizardWidth = 460;

// 进程内单例（懒建；随进程退出回收，同 DshFloatingBall 所有权口径）
QPointer<DshSetupWizard> g_instance;

QString mbString(qint64 bytes)
{
    return QString::number(qMax<qint64>(0, bytes) / (1024.0 * 1024.0), 'f', 1);
}

QString speedString(double bytesPerSec)
{
    if (bytesPerSec >= 1024.0 * 1024.0)
        return QStringLiteral("%1 MB/s").arg(
            QString::number(bytesPerSec / 1024.0 / 1024.0, 'f', 1));
    return QStringLiteral("%1 KB/s").arg(
        QString::number(qMax(0.0, bytesPerSec) / 1024.0, 'f', 0));
}

QString etaString(qint64 remainingBytes, double bytesPerSec)
{
    if (bytesPerSec <= 1.0)
        return QStringLiteral("剩余时间未知");
    const qint64 sec = qMax<qint64>(1, qRound64(remainingBytes / bytesPerSec));
    if (sec >= 60)
        return QStringLiteral("剩余约 %1 分 %2 秒").arg(sec / 60).arg(sec % 60);
    return QStringLiteral("剩余约 %1 秒").arg(sec);
}
} // namespace

void DshSetupWizard::ensureShown(const QString &targetExe)
{
    if (!g_instance)
        g_instance = new DshSetupWizard();
    auto *w = g_instance.data();
    w->m_targetExe = targetExe;
    w->m_service->setTargetExe(targetExe);
    w->show();
    w->raise();
    w->activateWindow();
    // 已装好/在途不重跑；失败/取消/未开始 → 重入（.part 自动续传）
    const auto p = w->m_service->phase();
    if (p == DshDesktopSetupService::Phase::Idle
        || p == DshDesktopSetupService::Phase::Failed
        || p == DshDesktopSetupService::Phase::Cancelled)
        w->m_service->start();
}

DshSetupWizard::DshSetupWizard(QWidget *parent)
    : QWidget(parent, Qt::Dialog)
{
    setObjectName("dshSetupWizard");
    setWindowTitle(QStringLiteral("DeepSeek Harness 安装"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setFixedSize(kWizardWidth, 176);

    m_service = new DshDesktopSetupService(this);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(24, 20, 24, 16);
    lay->setSpacing(10);

    m_status = new QLabel(this);
    m_status->setFont(uiFluentFont(fluent::kFontBodyLarge, QFont::DemiBold));
    lay->addWidget(m_status);

    m_detail = new QLabel(this);
    m_detail->setFont(uiFluentFont(fluent::kFontCaption));
    m_detail->setWordWrap(true);
    lay->addWidget(m_detail);

    m_bar = new QProgressBar(this);
    m_bar->setTextVisible(false);
    m_bar->setFixedHeight(8);
    lay->addWidget(m_bar);

    auto *btnRow = new QHBoxLayout();
    btnRow->setSpacing(8);
    btnRow->addStretch();
    m_cancelBtn = new QPushButton(QStringLiteral("取消"), this);
    m_retryBtn = new QPushButton(QStringLiteral("重试"), this);
    m_retryBtn->setObjectName("accentBtn");
    m_manualBtn = new QPushButton(QStringLiteral("手动安装"), this);
    m_closeBtn = new QPushButton(QStringLiteral("关闭"), this);
    btnRow->addWidget(m_cancelBtn);
    btnRow->addWidget(m_retryBtn);
    btnRow->addWidget(m_manualBtn);
    btnRow->addWidget(m_closeBtn);
    lay->addLayout(btnRow);

    connect(m_cancelBtn, &QPushButton::clicked, this, [this] {
        m_service->cancel(); // phaseChanged(Cancelled) → hide
    });
    connect(m_retryBtn, &QPushButton::clicked, this, [this] { m_service->start(); });
    connect(m_manualBtn, &QPushButton::clicked, this, [this] {
        // 已缓存安装包 → 调出官方安装界面；否则浏览器开官方下载位
        const QString cached = m_service->cachedInstallerPath();
        if (!cached.isEmpty()) {
            QProcess::startDetached(
                QStandardPaths::findExecutable(QStringLiteral("cmd.exe")),
                { QStringLiteral("/c"), QStringLiteral("start"), QStringLiteral(""),
                  QDir::toNativeSeparators(cached) });
            m_status->setText(QStringLiteral("已调出官方安装程序"));
            m_detail->setText(QStringLiteral(
                "按安装界面完成安装后，悬浮球 / Ctrl+Alt+G 即可唤起。"));
        } else {
            const QString url = m_service->releaseUrl().isEmpty()
                                    ? QString::fromLatin1(kOfficialDownloadUrl)
                                    : m_service->releaseUrl();
            QDesktopServices::openUrl(QUrl(url));
            m_status->setText(QStringLiteral("已打开浏览器下载"));
            m_detail->setText(QStringLiteral(
                "下载完成后运行安装包；装好后悬浮球 / Ctrl+Alt+G 即可唤起。"));
        }
        setButtons(false, false, false, true);
    });
    connect(m_closeBtn, &QPushButton::clicked, this, [this] {
        if (m_service->phase() == DshDesktopSetupService::Phase::Downloading
            || m_service->phase() == DshDesktopSetupService::Phase::Checking)
            m_service->cancel();
        else
            hide();
    });

    connect(m_service, &DshDesktopSetupService::phaseChanged, this,
            &DshSetupWizard::applyPhase);
    connect(m_service, &DshDesktopSetupService::downloadProgress, this,
            [this](qint64 received, qint64 total) {
                if (total > 0)
                    m_bar->setValue(int(qMin<qint64>(100, received * 100 / total)));
                m_detail->setText(progressDetail(received, total));
            });

    // 跟随系统明暗（CalendarSearchForm 同款）
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
            this, &DshSetupWizard::applyTheme);
    applyTheme();
}

// ---- 阶段 → 界面映射 ----

void DshSetupWizard::applyPhase(DshDesktopSetupService::Phase phase,
                                const QString &detail)
{
    using P = DshDesktopSetupService::Phase;
    const FluentTokens t = fluentTheme(systemSchemeDark());
    const QString ver = m_service->releaseVersion();
    m_detail->setStyleSheet(QStringLiteral("color: %1;").arg(t.textSecondary));

    switch (phase) {
    case P::Checking:
        m_status->setText(QStringLiteral("正在获取 DeepSeek Harness 版本信息…"));
        m_detail->setText(QStringLiteral("来源：DeepSeek 官方下载源 download.deepseek.com"));
        m_bar->setRange(0, 0); // 跑马灯
        setButtons(true, false, false, false);
        break;
    case P::Downloading:
        m_status->setText(QStringLiteral("正在下载 DeepSeek Harness %1")
                              .arg(ver.isEmpty() ? QStringLiteral("官方最新版")
                                                 : ver));
        m_bar->setRange(0, 100);
        m_bar->setValue(0);
        m_speedClock.restart(); // 速率差分基准（progressDetail 逐样本刷新）
        m_speedLastBytes = 0;
        setButtons(true, false, false, false);
        break;
    case P::Verifying:
        m_status->setText(QStringLiteral("正在校验安装包…"));
        m_detail->setText(QStringLiteral("SHA-512 完整性校验，请稍候"));
        m_bar->setRange(0, 0);
        setButtons(false, false, false, false);
        break;
    case P::Installing:
        m_status->setText(QStringLiteral("正在安装 DeepSeek Harness…"));
        m_detail->setText(QStringLiteral("静默安装中，约需一两分钟，请不要关闭"));
        m_bar->setRange(0, 0);
        setButtons(false, false, false, false);
        break;
    case P::Launching:
        m_status->setText(QStringLiteral("正在启动 DeepSeek Harness…"));
        m_detail->setText(QString());
        m_bar->setRange(0, 0);
        setButtons(false, false, false, false);
        break;
    case P::Done:
        m_status->setText(QStringLiteral("安装完成"));
        m_detail->setText(QStringLiteral("DeepSeek Harness 已启动。"));
        setButtons(false, false, false, false);
        QTimer::singleShot(1500, this, &QWidget::hide);
        break;
    case P::Failed:
        m_status->setText(QStringLiteral("安装失败"));
        m_detail->setText(detail);
        m_detail->setStyleSheet(QStringLiteral("color: %1;").arg(t.errText));
        m_bar->setRange(0, 100);
        m_bar->setValue(0);
        setButtons(false, true, true, true);
        break;
    case P::Cancelled:
    case P::Idle:
        hide();
        break;
    }
}

void DshSetupWizard::setButtons(bool cancel, bool retry, bool manual, bool close)
{
    m_cancelBtn->setVisible(cancel);
    m_retryBtn->setVisible(retry);
    m_manualBtn->setVisible(manual);
    m_closeBtn->setVisible(close);
}

// ---- 下载速率（逐进度信号差分采样） ----

QString DshSetupWizard::progressDetail(qint64 received, qint64 total) const
{
    const qint64 dt = m_speedClock.isValid() ? qMax<qint64>(1, m_speedClock.restart())
                                             : qint64(0);
    const double speed = dt > 0
        ? double(received - m_speedLastBytes) / double(dt) * 1000.0
        : 0.0;
    m_speedLastBytes = received;
    return QStringLiteral("%1 MB / %2 MB · %3 · %4")
        .arg(mbString(received), mbString(total), speedString(speed),
             etaString(total - received, speed));
}

// ---- Fluent token 主题（CalendarSearchForm 同款口径） ----

void DshSetupWizard::applyTheme()
{
    const FluentTokens t = fluentTheme(systemSchemeDark());
    setStyleSheet(QStringLiteral(
                      "#dshSetupWizard { background: %1; }"
                      "QLabel { color: %2; }"
                      "QProgressBar { background: %3; border: 1px solid %4;"
                      "  border-radius: 4px; }"
                      "QProgressBar::chunk { background: %5; border-radius: 3px; }")
                      .arg(t.bgBase, t.textPrimary, t.bgSubtle, t.cardStroke,
                           t.accent)
                  + fluentButtonQss(t));
    applyFluentWindowChrome(this, t.dark);
}

} // namespace poptools
