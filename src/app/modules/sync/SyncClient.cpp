#include "SyncClient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QUrl>

namespace goodybox {

namespace {
constexpr int kTransferTimeoutMs = 15000;
constexpr int kLongPollTimeoutMs = 35000; // 服务端挂起 ≤25s，客户端放宽到 35s
constexpr int kDefaultPullLimit = 200;
} // namespace

SyncClient::SyncClient(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
{
}

SyncClient::~SyncClient() = default;

void SyncClient::setCaCertificates(const QList<QSslCertificate> &cas)
{
    m_cas = cas;
}

void SyncClient::request(const QString &method, const QString &url, const QByteArray &body,
                         const QString &token, int timeoutMs,
                         const std::function<void(const QString &, const QJsonObject &)>
                             &done)
{
    QNetworkRequest req{QUrl(url)};
    req.setTransferTimeout(timeoutMs);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    if (!token.isEmpty())
        req.setRawHeader(QByteArrayLiteral("Authorization"),
                         QByteArrayLiteral("Bearer ") + token.toUtf8());
    if (!m_cas.isEmpty()) {
        // 证书钉扎（协议 §6）：只信自建 CA；其余任何 SslError 走 QNAM 默认
        // 失败路径（不 ignoreSslErrors），https 下中间人攻击直接失败
        QSslConfiguration cfg = req.sslConfiguration();
        cfg.setCaCertificates(m_cas);
        req.setSslConfiguration(cfg);
    }
    QNetworkReply *reply = body.isEmpty() ? m_nam->sendCustomRequest(req, method.toUtf8())
                                          : m_nam->sendCustomRequest(req, method.toUtf8(),
                                                                     body);
    connect(reply, &QNetworkReply::finished, this, [this, reply, done] {
        reply->deleteLater();
        const int status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray raw = reply->readAll();
        if (reply->error() != QNetworkReply::NoError) {
            // 401/403/404/5xx 在 Qt 会映射成 NetworkError（errorString 是英文
            // 泛化文案，协议 {"error"} 契约文案会丢）：服务端有响应（status>0）
            // 时错误详情一律取自响应体；纯连接层失败（无状态码）才回落 errorString
            QString detail = QString::fromUtf8(raw.left(200)).trimmed();
            if (detail.isEmpty())
                detail = reply->errorString();
            done(serverError(status, detail), {});
            return;
        }
        if (status < 200 || status >= 300) {
            done(serverError(status, QString::fromUtf8(raw.left(200))), {});
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            done(QStringLiteral("响应不是合法 JSON（HTTP %1）").arg(status), {});
            return;
        }
        done(QString(), doc.object());
    });
}

// 错误串统一形态：有 HTTP 状态 → "[HTTP <status>] <detail>"（detail 取服务端
// {"error"} 或退回载荷/本地描述）；无状态（网络层失败）→ 本地描述原文。
// 状态码前缀同时是调用方 401 判据（startsWith "[HTTP 401]"），不靠纯文案比对
QString SyncClient::serverError(int status, const QString &body)
{
    QString detail = body;
    const QJsonDocument doc = QJsonDocument::fromJson(body.toUtf8());
    if (doc.isObject()) {
        const QString err = doc.object().value(QStringLiteral("error")).toString();
        if (!err.isEmpty())
            detail = err;
    }
    if (status <= 0)
        return detail;
    return QStringLiteral("[HTTP %1] %2").arg(status).arg(detail);
}

void SyncClient::login(const QString &serverUrl, const QString &user,
                       const QString &pass, const QString &deviceName, AuthCallback done)
{
    QJsonObject body;
    body.insert(QStringLiteral("username"), user);
    body.insert(QStringLiteral("password"), pass);
    body.insert(QStringLiteral("deviceName"), deviceName);
    request(QStringLiteral("POST"), serverUrl + QStringLiteral("/api/v1/auth/login"),
            QJsonDocument(body).toJson(QJsonDocument::Compact), QString(),
            kTransferTimeoutMs,
            [done](const QString &err, const QJsonObject &resp) {
                done(err, resp.value(QStringLiteral("token")).toString(),
                     qint64(resp.value(QStringLiteral("deviceId")).toDouble(0)));
            });
}

void SyncClient::registerUser(const QString &serverUrl, const QString &user,
                              const QString &pass, const QString &invite,
                              const QString &deviceName, AuthCallback done)
{
    QJsonObject body;
    body.insert(QStringLiteral("username"), user);
    body.insert(QStringLiteral("password"), pass);
    body.insert(QStringLiteral("invite"), invite);
    body.insert(QStringLiteral("deviceName"), deviceName);
    request(QStringLiteral("POST"), serverUrl + QStringLiteral("/api/v1/auth/register"),
            QJsonDocument(body).toJson(QJsonDocument::Compact), QString(),
            kTransferTimeoutMs,
            [done](const QString &err, const QJsonObject &resp) {
                done(err, resp.value(QStringLiteral("token")).toString(),
                     qint64(resp.value(QStringLiteral("deviceId")).toDouble(0)));
            });
}

void SyncClient::logout(const QString &serverUrl, const QString &token, OkCallback done)
{
    request(QStringLiteral("POST"), serverUrl + QStringLiteral("/api/v1/auth/logout"),
            QByteArrayLiteral("{}"), token, kTransferTimeoutMs,
            [done](const QString &err, const QJsonObject &) { done(err); });
}

void SyncClient::changePassword(const QString &serverUrl, const QString &token,
                                const QString &oldPass, const QString &newPass,
                                AuthCallback done)
{
    QJsonObject body;
    body.insert(QStringLiteral("oldPassword"), oldPass);
    body.insert(QStringLiteral("newPassword"), newPass);
    request(QStringLiteral("POST"), serverUrl + QStringLiteral("/api/v1/auth/password"),
            QJsonDocument(body).toJson(QJsonDocument::Compact), token, kTransferTimeoutMs,
            [done](const QString &err, const QJsonObject &resp) {
                done(err, resp.value(QStringLiteral("token")).toString(),
                     qint64(resp.value(QStringLiteral("deviceId")).toDouble(0)));
            });
}

void SyncClient::pull(const QString &serverUrl, const QString &token, qint64 cursor,
                      int limit, PullCallback done)
{
    const QUrl url(serverUrl + QStringLiteral("/api/v1/sync/pull?cursor=%1&limit=%2")
                                      .arg(cursor)
                                      .arg(limit > 0 ? limit : kDefaultPullLimit));
    request(QStringLiteral("GET"), url.toString(), QByteArray(), token,
            kTransferTimeoutMs,
            [done](const QString &err, const QJsonObject &resp) {
                QVector<SyncItem> changes;
                const QJsonArray arr = resp.value(QStringLiteral("changes")).toArray();
                changes.reserve(arr.size());
                for (const auto &v : arr)
                    if (v.isObject())
                        changes.append(SyncItem::fromJson(v.toObject()));
                done(err, changes,
                     qint64(resp.value(QStringLiteral("cursor")).toDouble(0)));
            });
}

void SyncClient::push(const QString &serverUrl, const QString &token,
                      const QVector<SyncItem> &items, PushCallback done)
{
    QJsonObject body;
    QJsonArray arr;
    for (const SyncItem &it : items)
        arr.append(it.toJson());
    body.insert(QStringLiteral("items"), arr);
    request(QStringLiteral("POST"), serverUrl + QStringLiteral("/api/v1/sync/push"),
            QJsonDocument(body).toJson(QJsonDocument::Compact), token, kTransferTimeoutMs,
            [done](const QString &err, const QJsonObject &resp) {
                QVector<bool> applied;
                const QJsonArray a = resp.value(QStringLiteral("applied")).toArray();
                applied.reserve(a.size());
                for (const auto &v : a)
                    applied.append(v.toBool(false));
                done(err, applied,
                     qint64(resp.value(QStringLiteral("cursor")).toDouble(0)));
            });
}

void SyncClient::wait(const QString &serverUrl, const QString &token, qint64 cursor,
                      WaitCallback done)
{
    const QUrl url(serverUrl + QStringLiteral("/api/v1/sync/wait?cursor=%1").arg(cursor));
    request(QStringLiteral("GET"), url.toString(), QByteArray(), token,
            kLongPollTimeoutMs,
            [done](const QString &err, const QJsonObject &resp) {
                done(err, qint64(resp.value(QStringLiteral("cursor")).toDouble(0)));
            });
}

void SyncClient::relayWait(const QString &serverUrl, const QString &token, qint64 sinceMs,
                           RelayWaitCallback done)
{
    const QUrl url(serverUrl + QStringLiteral("/api/v1/relay/wait?since=%1&role=desktop").arg(sinceMs));
    request(QStringLiteral("GET"), url.toString(), QByteArray(), token,
            kLongPollTimeoutMs,
            [done](const QString &err, const QJsonObject &resp) {
                done(err,
                     qint64(resp.value(QStringLiteral("latestUpdatedAt")).toDouble(0)),
                     resp.value(QStringLiteral("pendingCount")).toInt(0));
            });
}

void SyncClient::relayPending(const QString &serverUrl, const QString &token,
                              RelayJobsCallback done)
{
    request(QStringLiteral("GET"), serverUrl + QStringLiteral("/api/v1/relay/pending?limit=5"),
            QByteArray(), token, kTransferTimeoutMs,
            [done](const QString &err, const QJsonObject &resp) {
                QVector<RelayJob> jobs;
                const QJsonArray arr = resp.value(QStringLiteral("jobs")).toArray();
                jobs.reserve(arr.size());
                for (const auto &v : arr) {
                    if (!v.isObject())
                        continue;
                    const QJsonObject o = v.toObject();
                    RelayJob j;
                    j.id = o.value(QStringLiteral("id")).toString();
                    j.status = o.value(QStringLiteral("status")).toString();
                    j.encrypted = o.value(QStringLiteral("encrypted")).toBool(false);
                    j.commandPayload = o.value(QStringLiteral("commandPayload")).toString();
                    j.updatedAt = qint64(o.value(QStringLiteral("updatedAt")).toDouble(0));
                    if (!j.id.isEmpty())
                        jobs.append(j);
                }
                done(err, jobs,
                     qint64(resp.value(QStringLiteral("latestUpdatedAt")).toDouble(0)));
            });
}

void SyncClient::relayClaim(const QString &serverUrl, const QString &token,
                            const QString &jobId, RelayJobCallback done)
{
    request(QStringLiteral("POST"),
            serverUrl + QStringLiteral("/api/v1/relay/jobs/%1/claim").arg(jobId),
            QByteArrayLiteral("{}"), token, kTransferTimeoutMs,
            [done](const QString &err, const QJsonObject &resp) {
                RelayJob j;
                j.id = resp.value(QStringLiteral("id")).toString();
                j.status = resp.value(QStringLiteral("status")).toString();
                j.encrypted = resp.value(QStringLiteral("encrypted")).toBool(false);
                j.commandPayload = resp.value(QStringLiteral("commandPayload")).toString();
                j.updatedAt = qint64(resp.value(QStringLiteral("updatedAt")).toDouble(0));
                done(err, j);
            });
}

void SyncClient::relaySubmitResult(const QString &serverUrl, const QString &token,
                                   const QString &jobId, const QString &status,
                                   const QString &payload, bool encrypted,
                                   const QString &errorMsg, OkCallback done)
{
    QJsonObject body;
    body.insert(QStringLiteral("status"), status);
    body.insert(QStringLiteral("payload"), payload);
    body.insert(QStringLiteral("encrypted"), encrypted);
    body.insert(QStringLiteral("error"), errorMsg);
    request(QStringLiteral("POST"),
            serverUrl + QStringLiteral("/api/v1/relay/jobs/%1/result").arg(jobId),
            QJsonDocument(body).toJson(QJsonDocument::Compact), token, kTransferTimeoutMs,
            [done](const QString &err, const QJsonObject &) { done(err); });
}

void SyncClient::relayPushNotice(const QString &serverUrl, const QString &token,
                                 const QString &noticeId, const QString &titlePayload,
                                 const QString &bodyPayload, bool encrypted, OkCallback done)
{
    QJsonObject body;
    body.insert(QStringLiteral("id"), noticeId);
    body.insert(QStringLiteral("titlePayload"), titlePayload);
    body.insert(QStringLiteral("bodyPayload"), bodyPayload);
    body.insert(QStringLiteral("encrypted"), encrypted);
    request(QStringLiteral("POST"),
            serverUrl + QStringLiteral("/api/v1/relay/notice"),
            QJsonDocument(body).toJson(QJsonDocument::Compact), token, kTransferTimeoutMs,
            [done](const QString &err, const QJsonObject &) { done(err); });
}

} // namespace goodybox
