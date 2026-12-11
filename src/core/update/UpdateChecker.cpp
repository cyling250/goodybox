#include "UpdateChecker.h"

#include "core/settings/Settings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>

namespace goodybox {

namespace {
constexpr char kLatestUrl[] =
    "https://api.github.com/repos/cyling250/goodybox/releases/latest";
constexpr int kTimeoutMs = 10000;

// 版本比较 isNewerThan / 安装包直链筛选 installerUrlFromAssets 收敛为
// UpdateChecker.h 的纯函数（可测，无 IO 依赖），此处不再重复实现。
} // namespace

UpdateChecker::UpdateChecker(QObject *parent)
    : QObject(parent)
{
}

void UpdateChecker::checkForUpdates(bool interactive)
{
    if (!m_nam)
        m_nam = new QNetworkAccessManager(this);
    QNetworkRequest req{QUrl(QLatin1String(kLatestUrl))}; // 大括号：避开 vexing parse
    req.setTransferTimeout(kTimeoutMs);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setRawHeader(QByteArrayLiteral("Accept"),
                     QByteArrayLiteral("application/vnd.github+json"));
    // 私有仓凭据（2026-12-11）：ini 有 token 则带 Bearer（每次检查现读，
    // 设置页改完即生效）；空 = 匿名，公开仓行为不变。GitHub 对
    // browser_download_url 302 的预签名跳转无需凭据随行，QNAM 默认跟随即可
    const QString token = Settings::instance().updateGithubToken().trimmed();
    if (!token.isEmpty())
        req.setRawHeader(QByteArrayLiteral("Authorization"),
                         QByteArrayLiteral("Bearer ") + token.toUtf8());
    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, interactive] {
        reply->deleteLater();
        const QString reason =
            QStringLiteral("无法获取 GitHub Release 信息（请检查网络连接）");
        if (reply->error() != QNetworkReply::NoError) {
            if (interactive)
                emit checkFailed(reason);
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const QString tag = root.value(QLatin1String("tag_name")).toString();
        const QString url = root.value(QLatin1String("html_url")).toString();
        if (tag.isEmpty() || url.isEmpty()) {
            if (interactive)
                emit checkFailed(reason);
            return;
        }
        if (!isNewerThan(tag, QLatin1String(GOODYBOX_VERSION))) {
            if (interactive)
                emit upToDate();
            return;
        }
        // T-077 自动更新：安装包直链由纯函数 installerUrlFromAssets（UpdateChecker.h）
        // 筛选；无资产（源码-only 发布）直链留空——上层仅提示跳转下载页
        emit updateAvailable(tag, url,
                             installerUrlFromAssets(root.value(QLatin1String("assets")).toArray()));
    });
}

} // namespace goodybox
