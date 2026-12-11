#pragma once

#include <QObject>
#include <QString>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QRegularExpression>
#include <QStringList>

class QNetworkAccessManager;

namespace goodybox {

// 三段数值版本比较（纯函数，UpdateChecker 与单元测试共用）：容错 "v" 前缀与
// "0.5" / "0.5.0" 段数差；解析失败（预发布标签等）一律视为不比当前新
//（宁可不提示也不误报）
inline bool isNewerThan(const QString &tag, const QString &current)
{
    const auto parse = [](const QString &raw) {
        QString t = raw.trimmed();
        if (t.startsWith(QLatin1Char('v')) || t.startsWith(QLatin1Char('V')))
            t.remove(0, 1);
        QList<int> out;
        const QStringList parts = t.split(QLatin1Char('.'));
        out.reserve(parts.size());
        for (const QString &p : parts) {
            bool ok = false;
            const int v = p.toInt(&ok);
            if (!ok)
                return QList<int>();
            out.append(v);
        }
        return out;
    };
    const QList<int> a = parse(tag);
    const QList<int> b = parse(current);
    if (a.isEmpty() || b.isEmpty())
        return false;
    const int n = qMax(a.size(), b.size());
    for (int i = 0; i < n; ++i) {
        const int x = i < a.size() ? a.at(i) : 0;
        const int y = i < b.size() ? b.at(i) : 0;
        if (x != y)
            return x > y;
    }
    return false;
}

// Release assets 里找安装包下载 URL（GoodyBox-Setup-*.exe 命中项的 assets
// 数组 url 字段 = API 资产端点）。选 API 端点而非 browser_download_url：
// 私有仓下 web 直链对 fine-grained token 拒收（404 实证 2026-12-11），而
// API 端点带 Accept: application/octet-stream 公开仓匿名 / 私有仓 Bearer
// 双通（Downloader 侧加该 Accept 头）；无安装包资产（源码-only 发布）返回
// 空串——上层仅提示跳转下载页。纯函数（只筛 assets 数组，无网络 IO），单元
// 测试共用
inline QString installerUrlFromAssets(const QJsonArray &assets)
{
    static const QRegularExpression setupRe(
        QStringLiteral("GoodyBox-Setup-.*\\.exe$"),
        QRegularExpression::CaseInsensitiveOption);
    for (const QJsonValue &a : assets) {
        const QJsonObject asset = a.toObject();
        const QString name = asset.value(QLatin1String("name")).toString();
        const QString dl = asset.value(QLatin1String("url")).toString();
        if (!dl.isEmpty() && setupRe.match(name).hasMatch())
            return dl;
    }
    return QString();
}

// ============================================================
// GitHub Release 更新自查：GET /repos/cyling250/goodybox/releases/latest，
// 取 tag_name 与编译期注入的 GOODYBOX_VERSION 做三段数值比较。
// interactive=true（关于对话框手动检查）：无更新/失败也提示；
// interactive=false（启动自动检查）：仅发现新版时回调，其余静默（不打扰）。
// 网络全程 QNetworkAccessManager 异步 + 10s 超时（GUI 线程红线：无阻塞调用）。
//
// T-077 自动更新：updateAvailable 附带安装包下载 URL（assets 里
// GoodyBox-Setup-*.exe 的 API 资产端点 url，供 UpdateDownloader 以
// Accept: application/octet-stream 下载静默安装，私有仓带 Bearer 凭据）；
// Release 无安装包资产时 URL 为空（仅提示跳转页）。
// ============================================================
class UpdateChecker : public QObject
{
    Q_OBJECT
public:
    explicit UpdateChecker(QObject *parent = nullptr);

    void checkForUpdates(bool interactive);

signals:
    void updateAvailable(const QString &version, const QString &releaseUrl,
                         const QString &installerUrl);
    void upToDate();
    void checkFailed(const QString &reason);

private:
    QNetworkAccessManager *m_nam = nullptr;
};

} // namespace goodybox
