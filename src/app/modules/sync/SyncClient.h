#pragma once

#include <QObject>
#include <QString>
#include <functional>

#include "core/sync/SyncTypes.h"

class QNetworkAccessManager;
class QSslCertificate;

namespace goodybox {

// ============================================================
// 同步 HTTP 客户端（T-130/T-132；协议真源 server/docs/protocol.md）。
//
// QNetworkAccessManager 异步实现（UpdateDownloader 同款先例，主线程零阻塞）；
// 每端点一个公开方法 + 完成回调（err 为空串 = 成功）。回调在主线程触发。
// 超时按端点区分：普通请求 15s；/sync/wait 长轮询服务端挂起 ≤25s → 35s。
//
// TLS：https 请求统一挂 setCaCertificates 注入的自建 CA（证书钉扎，协议
// §6）；任何 SslError 走 QNAM 默认失败路径，绝不忽略（防降级 MITM）。
// CA 列表为空且 URL 为 https 时按系统 CA 校验（自签名必然失败，属配置缺失）。
// ============================================================
class SyncClient : public QObject
{
    Q_OBJECT
public:
    explicit SyncClient(QObject *parent = nullptr);
    ~SyncClient() override;

    // 注入钉扎 CA（PEM；空列表 = 不动 TLS 配置）。init 时读 CA 文件一次
    void setCaCertificates(const QList<QSslCertificate> &cas);

    using AuthCallback = std::function<void(const QString &err, const QString &token,
                                            qint64 deviceId)>;
    using OkCallback = std::function<void(const QString &err)>;
    using PullCallback = std::function<void(const QString &err,
                                            const QVector<SyncItem> &changes, qint64 cursor)>;
    using PushCallback = std::function<void(const QString &err,
                                            const QVector<bool> &applied, qint64 cursor)>;
    using WaitCallback = std::function<void(const QString &err, qint64 cursor)>;

    // ---- 账号端点（协议 §2）----
    void login(const QString &serverUrl, const QString &user, const QString &pass,
               const QString &deviceName, AuthCallback done);
    void registerUser(const QString &serverUrl, const QString &user, const QString &pass,
                      const QString &invite, const QString &deviceName, AuthCallback done);
    void logout(const QString &serverUrl, const QString &token, OkCallback done);
    void changePassword(const QString &serverUrl, const QString &token,
                        const QString &oldPass, const QString &newPass, AuthCallback done);

    // ---- 同步端点（协议 §4）----
    void pull(const QString &serverUrl, const QString &token, qint64 cursor, int limit,
              PullCallback done);
    void push(const QString &serverUrl, const QString &token,
              const QVector<SyncItem> &items, PushCallback done);
    // 长轮询（协议 v1.1 §4.5）：服务端挂起 ≤25s，同账号 push 即唤醒；返回
    // 当前账号游标（err 空且 cursor 与本端一致 = 无变更）
    void wait(const QString &serverUrl, const QString &token, qint64 cursor,
              WaitCallback done);

    // 手机远程派活中继（RelayJob 结构体）
    struct RelayJob
    {
        QString id;
        QString status;
        bool encrypted = false;
        QString commandPayload;
        qint64 updatedAt = 0;
    };
    using RelayWaitCallback = std::function<void(const QString &err, qint64 latestUpdatedAt, int pendingCount)>;
    using RelayJobsCallback = std::function<void(const QString &err, const QVector<RelayJob> &jobs, qint64 latestUpdatedAt)>;
    using RelayJobCallback = std::function<void(const QString &err, const RelayJob &job)>;

    void relayWait(const QString &serverUrl, const QString &token, qint64 sinceMs,
                   RelayWaitCallback done);
    void relayPending(const QString &serverUrl, const QString &token, RelayJobsCallback done);
    void relayClaim(const QString &serverUrl, const QString &token, const QString &jobId,
                    RelayJobCallback done);
    void relaySubmitResult(const QString &serverUrl, const QString &token, const QString &jobId,
                           const QString &status, const QString &payload, bool encrypted,
                           const QString &errorMsg, OkCallback done);
    void relayPushNotice(const QString &serverUrl, const QString &token, const QString &noticeId,
                         const QString &titlePayload, const QString &bodyPayload, bool encrypted,
                         OkCallback done);

private:
    // 通用请求：JSON 收口解析、错误串提取（[HTTP <status>] 前缀）、回调主线程触发；
    // body 为空 = GET 语义；timeoutMs 供长轮询放宽
    void request(const QString &method, const QString &url, const QByteArray &body,
                 const QString &token, int timeoutMs,
                 const std::function<void(const QString &err,
                                          const QJsonObject &resp)> &done);
    static QString serverError(int status, const QString &body);

    QNetworkAccessManager *m_nam = nullptr;
    QList<QSslCertificate> m_cas;
};

} // namespace goodybox
