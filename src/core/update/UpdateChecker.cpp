#include "UpdateChecker.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>

namespace poptools {

namespace {
constexpr char kLatestUrl[] =
    "https://api.github.com/repos/cyling250/poptools/releases/latest";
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
        if (!isNewerThan(tag, QLatin1String(POPTOOLS_VERSION))) {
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

} // namespace poptools
