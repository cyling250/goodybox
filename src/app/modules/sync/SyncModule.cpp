#include "SyncModule.h"

#include "app/AppServices.h"
#include "core/calendar/CalendarSettings.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "core/sync/E2eeCrypto.h"
#include "core/sync/SyncEngine.h"
#include "SyncClient.h" // 同目录（modules/sync/）

#include <QCryptographicHash>
#include <QDebug>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslCertificate>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

namespace goodybox {

namespace {
constexpr int kReconcileIntervalMs = 5 * 60 * 1000; // 兜底定时对账（长轮询安全网）
constexpr int kProbeIntervalMs = 30 * 60 * 1000;    // 状态探针间隔（§2.4，见 init 装配）
constexpr int kWatchDebounceMs = 300;
constexpr int kPushDebounceMs = 3000;
constexpr int kStartupDelayMs = 8000;               // 启动首拉（红线 6 避让）
constexpr int kPullPageSize = 200;
constexpr int kPushBatchSize = 100;                 // 分批推送上限（服务端硬限 500，与移动端对齐）
constexpr int kMaxConflictFollowups = 2;            // 单次变更链冲突补拉上限（防异常响应死循环）

// 401 判据：SyncClient 错误串统一带 "[HTTP <status>]" 前缀（见 serverError），
// 服务端 JSON error 会顶掉状态码文案，裸字符串比对必然漏判
bool isAuthError(const QString &err)
{
    return err.startsWith(QStringLiteral("[HTTP 401]"));
}
} // namespace

// tasks.json 内容指纹：全部写者（面板 store.save / MCP todo 工具 / 导入 /
// 提醒扫描补 id）都落这一个文件，指纹变化 = 本地有变更（ai/notified 翻转
// 也会触发指纹变化，detect 阶段按内容 diff 自然滤掉，白跑一轮对账可忽略）
static QByteArray fileFingerprint()
{
    QFile f(CalendarSettings::tasksPath());
    const QByteArray raw = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    return QCryptographicHash::hash(raw, QCryptographicHash::Md5);
}

bool SyncModule::active() const
{
    const Settings &s = Settings::instance();
    return s.syncEnabled() && !s.syncToken().isEmpty() && !serverUrl().isEmpty();
}

void SyncModule::init(AppServices &services)
{
    m_services = &services;
    m_hub = new QObject(); // 无 parent：shutdown 统一 delete（模块非 QObject）
    m_client = new SyncClient(m_hub);
    m_gahNam = new QNetworkAccessManager(m_hub);
    m_state = SyncState::load();
    m_lastFileHash = fileFingerprint();
    reloadE2eeKey();

    // 钉扎 CA（协议 §6）：设置页指定路径优先，缺省 dataRoot/sync/ca.crt；
    // 抽为热重载方法，设置页修改 CA 路径保存后即时生效，无需重启
    reloadCaCertificates(true);

    // 目录监听：tasks.json 所在目录（QFileSystemWatcher 自带线程，主线程只
    // 收信号；fileChanged 模式在 QSaveFile 原子替换后会失联，故监听目录）
    m_watcher = new QFileSystemWatcher(m_hub);
    if (!m_watcher->addPath(Paths::calendarDir()))
        qWarning("SyncModule: 监听 calendar 目录失败，退化为 5 分钟定时对账");
    m_watchDebounce = new QTimer(m_hub);
    m_watchDebounce->setSingleShot(true);
    m_watchDebounce->setInterval(kWatchDebounceMs);
    // 目录事件 300ms 合并（一次保存可能连发多个事件）；m_hub 作上下文，亡则断
    QObject::connect(m_watcher, &QFileSystemWatcher::directoryChanged, m_hub,
            [this] {
                qDebug("SyncModule: directoryChanged 触发");
                m_watchDebounce->start();
            });
    QObject::connect(m_watchDebounce, &QTimer::timeout, m_hub, [this] {
        // T-147 修复：不再按指纹「未变」跳过——指纹比对与自身拉取回写/外部写入
        // 存在 300ms 竞态窗口，误跳过会让外部编辑滞留到 5 分钟兜底定时器才推
        // （跨端 3-5 分钟元凶之二）。目录事件一律排程对账：无变更轮是廉价
        // pull 空转（自有写多花一次），换「编辑永不滞留」；m_busy/kickAgain 合流
        const QByteArray now = fileFingerprint();
        m_lastFileHash = now;
        qDebug("SyncModule: 目录事件 → 排程对账");
        m_pushDebounce->start(); // 本地变更 3s 防抖后对账（需求书 §6）
    });

    m_pushDebounce = new QTimer(m_hub);
    m_pushDebounce->setSingleShot(true);
    m_pushDebounce->setInterval(kPushDebounceMs);
    QObject::connect(m_pushDebounce, &QTimer::timeout, m_hub, [this] { reconcile(); });

    m_reconcileTimer = new QTimer(m_hub);
    m_reconcileTimer->setInterval(kReconcileIntervalMs);
    QObject::connect(m_reconcileTimer, &QTimer::timeout, m_hub, [this] { reconcile(); });

    m_probeTimer = new QTimer(m_hub);
    m_probeTimer->setInterval(kProbeIntervalMs);
    // 30 分钟状态探针（§2.4）：探针=一次普通对账——pull 即过服务端 token
    // 校验，401 走 handleAuthLost 弹窗链路；兜住「同步开着但长时间零变更」
    // 期间服务端改密/吊销的感知空洞。首 tick 在 30 分钟后，天然避让启动首拉
    QObject::connect(m_probeTimer, &QTimer::timeout, m_hub, [this] { reconcile(); });

    m_waitBackoff = new QTimer(m_hub);
    m_waitBackoff->setSingleShot(true);
    QObject::connect(m_waitBackoff, &QTimer::timeout, m_hub, [this] { kickLongPoll(); });

    m_reconcileBackoff = new QTimer(m_hub);
    m_reconcileBackoff->setSingleShot(true);
    // 对账失败冷却（§2.5）：超时经 3s 防抖入口触发（scheduleReconcile 唯一
    // 入口，单飞语义不变）。与 m_waitBackoff 职责不同——那边管唤醒通道的
    // 快速重挂（5s→60s），这边管对账通道的失败冷却；401 清 token 门控不进
    QObject::connect(m_reconcileBackoff, &QTimer::timeout, m_hub,
            [this] { scheduleReconcile(); });

    m_relayBackoff = new QTimer(m_hub);
    m_relayBackoff->setSingleShot(true);
    QObject::connect(m_relayBackoff, &QTimer::timeout, m_hub, [this] { kickRelayPoll(); });

    // 设置变更广播：开关/地址变更即时启停（m_hub 作上下文，亡则自动断）
    QObject::connect(&services, &AppServices::settingsChanged, m_hub,
            [this] { applyEnabledState(false); });

    // ---- 能力槽发布（设置页三弹窗与状态行消费）----
    services.syncNow = [this] { reconcile(); };
    services.syncStatusLine = [this] { return statusLine(); };
    services.relayPushDesktopNotice = [this](const QString &title, const QString &body) {
        pushDesktopNoticeToMobile(title, body);
    };
    services.syncLogin = [this](const QString &user, const QString &pass,
                                const std::function<void(const QString &)> &done) {
        const QString url = serverUrl();
        const QString guard = authRequestError(url, user, pass);
        if (!guard.isEmpty()) {
            done(guard);
            return;
        }
        m_client->login(url, user, pass, deviceName(),
                        [this, user, done](const QString &err, const QString &token,
                                           qint64 deviceId) {
                            handleAuthSuccess(user, err, token, deviceId, done);
                        });
    };
    services.syncRegister = [this](const QString &user, const QString &pass,
                                   const QString &invite,
                                   const std::function<void(const QString &)> &done) {
        const QString url = serverUrl();
        const QString guard = authRequestError(url, user, pass);
        if (!guard.isEmpty()) {
            done(guard);
            return;
        }
        m_client->registerUser(url, user, pass, invite, deviceName(),
                               [this, user, done](const QString &err,
                                                  const QString &token,
                                                  qint64 deviceId) {
                                   handleAuthSuccess(user, err, token, deviceId, done);
                               });
    };
    // 改密（T-132）：成功即换发新 token（当前设备轮换，其他会话被吊销）
    services.syncChangePassword =
        [this](const QString &oldPass, const QString &newPass,
               const std::function<void(const QString &)> &done) {
            const QString url = serverUrl();
            const QString token = Settings::instance().syncToken();
            if (url.isEmpty() || token.isEmpty()) {
                done(QStringLiteral("未登录"));
                return;
            }
            m_client->changePassword(url, token, oldPass, newPass,
                                     [this, done](const QString &err,
                                                  const QString &newToken,
                                                  qint64 deviceId) {
                                         if (err.isEmpty()) {
                                             Settings &s = Settings::instance();
                                             s.setSyncToken(newToken);
                                             s.setSyncDeviceId(deviceId);
                                             m_lastError.clear();
                                         } else {
                                             m_lastError = err;
                                         }
                                         done(err);
                                     });
        };
    services.syncLogout = [this](const std::function<void(const QString &)> &done) {
        const QString url = serverUrl();
        const QString token = Settings::instance().syncToken();
        const auto finish = [this, done](const QString &err) {
            // 无论服务端结果如何，本地凭据一律清除（吊销后 401 同视为退出成功）；
            // 主动登出不接 401 弹窗，护栏一并复位（下次登录后失效可再弹）
            m_authLostPrompted = false;
            Settings &s = Settings::instance();
            s.setSyncToken(QString());
            s.setSyncDeviceId(0);
            done(err);
        };
        if (url.isEmpty() || token.isEmpty()) {
            finish(QString());
            return;
        }
        m_client->logout(url, token, finish);
    };
    services.syncE2eeEnabled = [this] {
        return m_e2eeKey.size() == e2ee::kKeyBytes;
    };
    services.syncSetE2eePassphrase = [this](const QString &passphrase) -> bool {
        Settings &s = Settings::instance();
        const QString trimmed = passphrase.trimmed();
        if (trimmed.isEmpty()) {
            m_e2eeKey.clear();
            s.setSyncE2eeKeyDpapi(QString());
            return true;
        }
        const QByteArray key = e2ee::deriveMasterKey(s.syncUsername(), trimmed);
        if (key.size() != e2ee::kKeyBytes)
            return false;
        const QString dpapi = e2ee::protectKeyDpapi(key);
        if (dpapi.isEmpty())
            return false;
        m_e2eeKey = key;
        s.setSyncE2eeKeyDpapi(dpapi);
        // 启用/更换加密口令后，重置本地镜像并触发全量加密同步
        m_state.clear();
        m_state.save();
        if (active())
            reconcile();
        return true;
    };

    applyEnabledState(true);
}

void SyncModule::shutdown()
{
    if (m_services) {
        m_services->syncNow = nullptr;
        m_services->syncStatusLine = nullptr;
        m_services->syncLogin = nullptr;
        m_services->syncRegister = nullptr;
        m_services->syncChangePassword = nullptr;
        m_services->syncLogout = nullptr;
        m_services->syncSetE2eePassphrase = nullptr;
        m_services->syncE2eeEnabled = nullptr;
        m_services->relayPushDesktopNotice = nullptr;
        m_services = nullptr;
    }
    delete m_hub; // 级联销毁 client/timers/watcher；挂 hub 的连接自动断
    m_hub = nullptr;
    m_client = nullptr;
    m_gahNam = nullptr;
    m_watcher = nullptr;
    m_reconcileTimer = nullptr;
    m_probeTimer = nullptr;
    m_watchDebounce = nullptr;
    m_pushDebounce = nullptr;
    m_waitBackoff = nullptr;
    m_reconcileBackoff = nullptr;
    m_relayBackoff = nullptr;
    m_e2eeKey.clear();
}

void SyncModule::reloadCaCertificates(bool force)
{
    if (!m_client)
        return;
    QString caPath = Settings::instance().syncCaCertPath().trimmed();
    if (caPath.isEmpty()) {
        caPath = Paths::syncDir() + QStringLiteral("/ca.crt");
        if (!QFileInfo::exists(caPath)) {
            QFile res(QStringLiteral(":/certs/goodybox_ca.crt"));
            if (res.open(QIODevice::ReadOnly)) {
                QDir().mkpath(Paths::syncDir());
                QFile out(caPath);
                if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    out.write(res.readAll());
                    out.close();
                }
            }
        }
    }
    if (!force && caPath == m_loadedCaPath)
        return;
    m_loadedCaPath = caPath;
    const QList<QSslCertificate> cas = QSslCertificate::fromPath(caPath, QSsl::Pem);
    m_client->setCaCertificates(cas);
    if (cas.isEmpty()) {
        const QString url = serverUrl();
        if (url.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)) {
            qWarning("SyncModule: CA 证书未找到（%s），https 同步不可用",
                     qPrintable(caPath));
        }
    }
}

// 开关语义（需求书回归红线：关 = 行为与无此功能一致）——定时器/监听全停，
// 在飞一轮对账让它自然结束（finishCycle 后不再排下一轮/不再挂长轮询）
void SyncModule::applyEnabledState(bool startupKick)
{
    reloadCaCertificates(false);
    reloadE2eeKey();
    if (active()) {
        const bool wasActive = m_reconcileTimer && m_reconcileTimer->isActive();
        if (!wasActive && m_reconcileTimer)
            m_reconcileTimer->start();
        if (!wasActive && m_probeTimer)
            m_probeTimer->start(); // 30 分钟探针随兜底对账同拍启停（§2.4）
        if (!wasActive) {
            resetReconcileBackoff(); // 关→开/重登：对账退避归零（不跨开关周期）
            m_waitTries = 0;         // 长轮询退避同步归零
            m_relayTries = 0;
        }
        if (startupKick && !m_startupPulled) {
            m_startupPulled = true; // 启动首拉只排一次（关→开不算启动）
            QTimer::singleShot(kStartupDelayMs, m_hub, [this] {
                reconcile();
                kickRelayPoll();
            });
        } else if (!startupKick && !wasActive) {
            // 非启动路径由关转开（登录成功/开关打开）：立即对账一轮并挂远程派活长轮询
            scheduleReconcile();
            kickRelayPoll();
        }
    } else {
        if (m_reconcileTimer)
            m_reconcileTimer->stop();
        if (m_probeTimer)
            m_probeTimer->stop();
        if (m_pushDebounce)
            m_pushDebounce->stop();
        if (m_waitBackoff)
            m_waitBackoff->stop();
        if (m_reconcileBackoff)
            m_reconcileBackoff->stop();
        if (m_relayBackoff)
            m_relayBackoff->stop();
    }
}

QString SyncModule::serverUrl() const
{
    QString url = Settings::instance().syncServerUrl().trimmed();
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    return url;
}

QString SyncModule::deviceName() const
{
    const QString saved = Settings::instance().syncDeviceName().trimmed();
    return saved.isEmpty()
               ? QSysInfo::machineHostName() + QStringLiteral("（GoodyBox 桌面）")
               : saved;
}

// 入参护栏（登录/注册共用，D4 去重抽并）：判定顺序与文案与抽并前逐字一致，
// 返回需直接回传 UI 的错误文案，空串 = 通过
QString SyncModule::authRequestError(const QString &url, const QString &user,
                                     const QString &pass) const
{
    if (user.isEmpty() || pass.isEmpty())
        return QStringLiteral("请填写用户名与密码");
    if (url.isEmpty())
        return QStringLiteral("请先填写服务器地址");
    return QString();
}

// 登录/注册回包共用（D4 去重抽并，两槽原先逐字重复约 35 行）：换账号护栏
//（镜像属于上个账号，清掉重对）+ 三 setter 落 ini + 401 弹窗护栏复位 +
// 对账退避归零，最后服务端 err 原样回传 UI（空串=成功）；行为与抽并前零变化
void SyncModule::handleAuthSuccess(const QString &user, const QString &err,
                                   const QString &token, qint64 deviceId,
                                   const std::function<void(const QString &)> &done)
{
    Settings &s = Settings::instance();
    if (err.isEmpty()) {
        if (!s.syncUsername().isEmpty()
            && s.syncUsername() != user
            && (!s.syncToken().isEmpty()
                || !m_state.items.isEmpty()))
            m_state.clear();
        s.setSyncUsername(user);
        s.setSyncToken(token);
        s.setSyncDeviceId(deviceId);
        m_lastError.clear();
        m_authLostPrompted = false; // 重登/注册成功：401 弹窗护栏复位（下次失效可再弹）
        resetReconcileBackoff();    // 登录/注册成功：对账退避归零
        m_waitTries = 0;
        m_conflictFollowups = 0;
    } else {
        m_lastError = err;
    }
    done(err);
}

void SyncModule::scheduleReconcile()
{
    if (m_pushDebounce)
        m_pushDebounce->start();
}

void SyncModule::reconcile()
{
    // 门控：未开启/未登录静默返回（状态行由 settingsChanged 路径维护）
    const Settings &s = Settings::instance();
    if (!s.syncEnabled() || s.syncToken().isEmpty() || serverUrl().isEmpty()) {
        qDebug("SyncModule: reconcile 门控拦截 enabled=%d tokenEmpty=%d",
               int(s.syncEnabled()), int(s.syncToken().isEmpty()));
        return;
    }
    // 任务库读写口缺失（日历模块被拔）→ 本轮作废。快照为空会把镜像全量误判
    // 成「本地已删」推墓碑清空云端——护栏必须有，且要挡在 detect 之前
    if (!m_services || !m_services->calendarSyncPrepare || !m_services->calendarSyncApply) {
        qDebug("SyncModule: reconcile 读写口缺失");
        return;
    }
    if (m_busy) {
        m_kickAgain = true; // 在飞：收尾后补跑一轮，收束最新变更
        return;
    }
    qDebug("SyncModule: reconcile 启动");
    m_busy = true;
    m_remoteAccum.clear();

    // ① 本地变更检测（T-132 两段式）：有基线者盖 pending（LWW 的本地编辑
    //    时刻）；无基线者暂存 m_unbaselined，等拉取后定性（服务端权威）
    const QVector<SyncEntry> snapshot =
        m_services->calendarSyncPrepare ? m_services->calendarSyncPrepare()
                                        : QVector<SyncEntry>();
    const LocalDiff diff =
        detectLocalChanges(m_state, snapshot, QDateTime::currentMSecsSinceEpoch());
    qDebug("SyncModule: detect 快照=%d confirmed=%d unbaselined=%d 游标=%lld",
           int(snapshot.size()), int(diff.confirmed.size()),
           int(diff.unbaselined.size()), m_state.cursor);
    m_unbaselined = diff.unbaselined;
    startPull();
}

void SyncModule::startPull()
{
    const QString token = Settings::instance().syncToken();
    const QString url = serverUrl();
    m_client->pull(url, token, m_state.cursor, kPullPageSize,
                   [this](const QString &err, const QVector<SyncItem> &changes,
                          qint64 cursor) {
                       if (!m_services) // shutdown 竞态：回调已断链路兜底
                           return;
                       if (isAuthError(err)) {
                           handleAuthLost();
                           finishCycle(false);
                           return;
                       }
                       if (!err.isEmpty()) {
                           m_lastError = err;
                           finishCycle(false);
                           return;
                       }
                       // ② E2EE 解密（历史明文自动透传；密文由本机 32B 主密钥解封）
                       QVector<SyncItem> decoded;
                       decoded.reserve(changes.size());
                       for (const SyncItem &it : changes) {
                           bool ok = true;
                           decoded.append(e2ee::decryptSyncItem(it, m_e2eeKey, &ok));
                           if (!ok)
                               m_lastError = QStringLiteral("存在端到端加密条目无法解密，请核对同步加密口令");
                       }
                       // 远端应用判据（镜像 LWW + 无基线条目服务端权威）逐页累积
                       m_remoteAccum += applyRemoteChanges(m_state, decoded);
                       m_state.cursor = cursor;
                       if (!changes.isEmpty()) {
                           startPull(); // 还有下一页
                           return;
                       }
                       // ③ 拉完：远端变更逐条合并进任务库（唯一远端写入口）
                       if (!m_remoteAccum.isEmpty() && m_services->calendarSyncApply) {
                           m_services->calendarSyncApply(m_remoteAccum);
                           m_remoteAccum.clear();
                       }
                       updateFileBaseline(); // 自写消触（防下一轮空对账）
                       // ④ 无基线条目定性：拉取后仍不在镜像 = 服务端没有 = 本地真新
                       finalizeUnbaselined(m_state, m_unbaselined,
                                           QDateTime::currentMSecsSinceEpoch());
                       m_unbaselined.clear();
                       // ⑤ 推送本地 pending（应用远端后重取快照，含搬完家的位置）
                       const QVector<SyncEntry> snapshot =
                           m_services->calendarSyncPrepare
                               ? m_services->calendarSyncPrepare()
                               : QVector<SyncEntry>();
                       const QVector<SyncItem> batch =
                           buildPushBatch(m_state, snapshot,
                                          QDateTime::currentMSecsSinceEpoch());
                       qDebug("SyncModule: 推送批=%d（快照=%d 游标=%lld）",
                              int(batch.size()), int(snapshot.size()), m_state.cursor);
                       if (batch.isEmpty()) {
                           m_conflictFollowups = 0;
                           // T-147 防竞态：批空=快照与镜像一致。若文件指纹仍漂离
                           // 基线，说明有外部写入未被内存库吸收（dirty 重载与
                           // 文件最终落盘的竞态，实测 CLI 直写曾滞留 5 分钟）——
                           // 快速补跑一轮直至指纹收敛，滞留编辑不丢
                           if (fileFingerprint() != m_lastFileHash) {
                               m_lastFileHash = fileFingerprint();
                               qDebug("SyncModule: 指纹漂离基线 → 1.5s 补跑");
                               QTimer::singleShot(1500, m_hub, [this] { reconcile(); });
                           }
                           finishCycle(true);
                           return;
                       }
                       pushChunks(batch, 0, false);
                   });
}

void SyncModule::pushChunks(const QVector<SyncItem> &allItems, int offset,
                            bool hadGapOrConflict)
{
    if (!m_services || !m_client)
        return;
    if (offset >= allItems.size()) {
        if (hadGapOrConflict && m_conflictFollowups < kMaxConflictFollowups) {
            ++m_conflictFollowups;
            m_kickAgain = true; // 有并发变更/冲突被拒：立即补拉收敛，不跳过中间游标
        } else {
            m_conflictFollowups = 0;
        }
        finishCycle(true);
        return;
    }
    const int count = qMin(kPushBatchSize, int(allItems.size()) - offset);
    const QVector<SyncItem> chunk = allItems.mid(offset, count);
    // 出站加密：若本机已设 E2EE 密钥，则仅上传密文信封（服务端盲存），镜像仍保留明文供 LWW 比对
    QVector<SyncItem> wireChunk;
    wireChunk.reserve(chunk.size());
    for (const SyncItem &it : chunk) {
        wireChunk.append(m_e2eeKey.size() == e2ee::kKeyBytes
                             ? e2ee::encryptSyncItem(it, m_e2eeKey)
                             : it);
    }
    const qint64 cursorBefore = m_state.cursor;
    const QString token = Settings::instance().syncToken();
    m_client->push(serverUrl(), token, wireChunk,
                   [this, allItems, offset, count, chunk, cursorBefore, hadGapOrConflict](
                       const QString &perr, const QVector<bool> &applied, qint64 pcursor) {
                       if (!m_services)
                           return;
                       if (isAuthError(perr)) {
                           handleAuthLost();
                           finishCycle(false);
                           return;
                       }
                       if (!perr.isEmpty()) {
                           m_lastError = perr;
                           finishCycle(false);
                           return;
                       }
                       commitPushResults(m_state, chunk, applied);
                       bool gapOrConflict = hadGapOrConflict;
                       if (canAdvanceCursorAfterPush(cursorBefore, chunk.size(), applied,
                                                     pcursor)) {
                           m_state.cursor = pcursor;
                       } else {
                           // 存在 applied=false 冲突或拉推间有其他设备提交的新 rev：
                           // 绝不快进游标，留待补拉拉回远端版本收敛
                           gapOrConflict = true;
                       }
                       pushChunks(allItems, offset + count, gapOrConflict);
                   });
}

// 对账退避复位（成功/登录/激活路径）：计数归零 + 停冷却定时器
void SyncModule::resetReconcileBackoff()
{
    m_reconcileTries = 0;
    if (m_reconcileBackoff)
        m_reconcileBackoff->stop();
}

void SyncModule::finishCycle(bool ok)
{
    m_busy = false;
    if (ok) {
        m_lastError.clear();
        m_lastSyncOk = QDateTime::currentDateTime();
        resetReconcileBackoff(); // 成功归零（对账通道冷却，仿 waitBackoff 语义）
    } else if (active()) {
        // 网络失败 → 对账冷却（§2.5，nextReconcileBackoffMs）。401 不进：
        // handleAuthLost 已清 token，active() 为假天然跳过（确定性失效重试
        // 无意义）；重登后广播 fresh 对账归零复位
        if (m_reconcileBackoff) {
            m_reconcileBackoff->start(nextReconcileBackoffMs(m_reconcileTries));
            ++m_reconcileTries;
        }
    }
    m_state.save(); // 体量条目级，收尾无条件落盘
    updateFileBaseline();
    const bool again = m_kickAgain;
    m_kickAgain = false;
    if (again && m_services && m_hub && Settings::instance().syncEnabled()) {
        QMetaObject::invokeMethod(m_hub, [this] { reconcile(); },
                                  Qt::QueuedConnection);
        return; // 补跑轮收尾后再挂长轮询
    }
    kickLongPoll(); // 正常收尾：带最新游标挂单，A 机变更秒级唤醒
    kickRelayPoll(); // 同步保活手机远程派活长轮询
}

void SyncModule::reloadE2eeKey()
{
    const QString blob = Settings::instance().syncE2eeKeyDpapi();
    m_e2eeKey = blob.isEmpty() ? QByteArray() : e2ee::unprotectKeyDpapi(blob);
}

void SyncModule::kickRelayPoll()
{
    if (!m_services || !m_hub || !m_client || !active() || m_relayWaitInFlight || m_relayJobRunning)
        return;
    m_relayWaitInFlight = true;
    m_client->relayWait(
        serverUrl(), Settings::instance().syncToken(), m_relaySinceMs,
        [this](const QString &err, qint64 latestUpdatedAt, int pendingCount) {
            m_relayWaitInFlight = false;
            if (!m_services || !m_hub || !active())
                return;
            if (isAuthError(err)) {
                handleAuthLost();
                return;
            }
            if (!err.isEmpty()) {
                if (m_relayBackoff) {
                    m_relayBackoff->start(nextLongPollBackoffMs(m_relayTries));
                    ++m_relayTries;
                }
                return;
            }
            m_relayTries = 0;
            if (latestUpdatedAt > m_relaySinceMs)
                m_relaySinceMs = latestUpdatedAt;
            if (pendingCount > 0) {
                fetchAndRunNextRelayJob();
            } else {
                kickRelayPoll();
            }
        });
}

void SyncModule::fetchAndRunNextRelayJob()
{
    if (!m_services || !m_hub || !m_client || !active() || m_relayJobRunning)
        return;
    m_relayJobRunning = true;
    m_client->relayPending(
        serverUrl(), Settings::instance().syncToken(),
        [this](const QString &err, const QVector<SyncClient::RelayJob> &jobs, qint64 latest) {
            if (!m_services || !m_hub || !active()) {
                m_relayJobRunning = false;
                return;
            }
            if (latest > m_relaySinceMs)
                m_relaySinceMs = latest;
            if (!err.isEmpty() || jobs.isEmpty()) {
                m_relayJobRunning = false;
                kickRelayPoll();
                return;
            }
            const SyncClient::RelayJob target = jobs.first();
            m_client->relayClaim(
                serverUrl(), Settings::instance().syncToken(), target.id,
                [this, target](const QString &claimErr, const SyncClient::RelayJob &claimed) {
                    if (!m_services || !m_hub || !active()) {
                        m_relayJobRunning = false;
                        return;
                    }
                    if (!claimErr.isEmpty()) {
                        // 409 已被其他在线桌面抢占 → 继续看下一条
                        m_relayJobRunning = false;
                        kickRelayPoll();
                        return;
                    }
                    const SyncClient::RelayJob job = claimed.id.isEmpty() ? target : claimed;
                    QString cmd = job.commandPayload;
                    const bool wantEncryptReply = job.encrypted || m_e2eeKey.size() == e2ee::kKeyBytes;
                    if (job.encrypted || e2ee::isEncryptedEnvelope(cmd)) {
                        const QByteArray aad = QByteArrayLiteral("relay-req:") + job.id.toUtf8();
                        const auto plain = e2ee::decryptEnvelope(m_e2eeKey, cmd, aad);
                        if (!plain.has_value()) {
                            m_client->relaySubmitResult(
                                serverUrl(), Settings::instance().syncToken(), job.id,
                                QStringLiteral("failed"), QString(), false,
                                QStringLiteral("桌面端未配置同步加密口令或口令不匹配，无法解密手机指令"),
                                [this](const QString &) {
                                    m_relayJobRunning = false;
                                    kickRelayPoll();
                                });
                            return;
                        }
                        cmd = QString::fromUtf8(*plain);
                    }
                    executeRemoteJobViaGah(job.id, cmd, wantEncryptReply);
                });
        });
}

void SyncModule::executeRemoteJobViaGah(const QString &jobId, const QString &command,
                                        bool replyEncrypted)
{
    const QString gwUrlStr =
        (m_services && m_services->gahGatewayUrl) ? m_services->gahGatewayUrl() : QString();
    const QUrl gwUrl(gwUrlStr);
    const QString gahToken = QUrlQuery(gwUrl).queryItemValue(QStringLiteral("token"));
    if (!gwUrl.isValid() || gwUrl.host().isEmpty() || gwUrl.port() <= 0 || gahToken.isEmpty()
        || !m_gahNam) {
        m_client->relaySubmitResult(
            serverUrl(), Settings::instance().syncToken(), jobId,
            QStringLiteral("failed"), QString(), false,
            QStringLiteral("桌面 GAH 管家未启动或网关未就绪"),
            [this](const QString &) {
                m_relayJobRunning = false;
                kickRelayPoll();
            });
        return;
    }

    QUrl chatUrl;
    chatUrl.setScheme(gwUrl.scheme().isEmpty() ? QStringLiteral("http") : gwUrl.scheme());
    chatUrl.setHost(gwUrl.host());
    chatUrl.setPort(gwUrl.port());
    chatUrl.setPath(QStringLiteral("/chat"));

    QNetworkRequest req(chatUrl);
    req.setTransferTimeout(180000); // 允许完整多轮工具调用（最长 3 分钟）
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader(QByteArrayLiteral("Authorization"),
                     QByteArrayLiteral("Bearer ") + gahToken.toUtf8());

    QJsonObject payload;
    payload.insert(QStringLiteral("text"),
                   QStringLiteral("[来自手机远程指令] ") + command);
    QNetworkReply *reply =
        m_gahNam->post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));

    QObject::connect(reply, &QNetworkReply::finished, m_hub,
                     [this, reply, jobId, replyEncrypted] {
                         reply->deleteLater();
                         if (!m_services || !m_hub || !m_client) {
                             m_relayJobRunning = false;
                             return;
                         }
                         const QByteArray raw = reply->readAll();
                         QString textOut;
                         QString errOut;
                         if (reply->error() != QNetworkReply::NoError) {
                             errOut = QStringLiteral("GAH 网关调用失败：") + reply->errorString();
                         } else {
                             // 解析 SSE data:{...}\n\n 流，聚合 delta 文本
                             const QList<QByteArray> frames = raw.split('\n');
                             for (const QByteArray &line : frames) {
                                 if (!line.startsWith("data:"))
                                     continue;
                                 const QJsonDocument d =
                                     QJsonDocument::fromJson(line.mid(5).trimmed());
                                 if (!d.isObject())
                                     continue;
                                 const QJsonObject o = d.object();
                                 const QString type = o.value(QStringLiteral("type")).toString();
                                 if (type == QLatin1String("delta"))
                                     textOut += o.value(QStringLiteral("text")).toString();
                                 else if (type == QLatin1String("error"))
                                     errOut = o.value(QStringLiteral("error")).toString();
                             }
                         }
                         const bool ok = errOut.isEmpty();
                         QString finalPayload = textOut.trimmed();
                         if (ok && finalPayload.isEmpty())
                             finalPayload = QStringLiteral("（桌面管家已执行完成，无文本输出）");
                         bool sentEncrypted = false;
                         if (ok && replyEncrypted && m_e2eeKey.size() == e2ee::kKeyBytes) {
                             const QByteArray aad =
                                 QByteArrayLiteral("relay-res:") + jobId.toUtf8();
                             const QString enc =
                                 e2ee::encryptEnvelope(m_e2eeKey, finalPayload.toUtf8(), aad);
                             if (!enc.isEmpty()) {
                                 finalPayload = enc;
                                 sentEncrypted = true;
                             }
                         }
                         if (m_services && m_services->notify) {
                             m_services->notify(
                                 QStringLiteral("手机远程管家"),
                                 ok ? QStringLiteral("已完成来自手机的远程指令并加密回传")
                                    : QStringLiteral("远程指令执行失败：") + errOut);
                         }
                         m_client->relaySubmitResult(
                             serverUrl(), Settings::instance().syncToken(), jobId,
                             ok ? QStringLiteral("done") : QStringLiteral("failed"),
                             finalPayload, sentEncrypted, errOut,
                             [this](const QString &) {
                                 m_relayJobRunning = false;
                                 // 立即检查是否还有下一条待执行指令
                                 kickRelayPoll();
                             });
                     });
}

// 长轮询（T-132）：单飞挂 /sync/wait；被唤醒且游标推进 → 立即对账；无变更
// → 原地重挂（服务端挂起 ≤25s，空闲态循环周期即 25s）；失败 → 指数退避重挂
void SyncModule::kickLongPoll()
{
    if (!m_services || !m_hub || !active() || m_waitInFlight || m_busy)
        return;
    m_waitInFlight = true;
    m_client->wait(serverUrl(), Settings::instance().syncToken(), m_state.cursor,
                   [this](const QString &err, qint64 cursor) {
                       m_waitInFlight = false;
                       if (!m_services || !m_hub)
                           return;
                       if (!Settings::instance().syncEnabled()
                           || Settings::instance().syncToken().isEmpty())
                           return; // 中途登出/关开关：不再挂
                       if (isAuthError(err)) {
                           handleAuthLost();
                           return;
                       }
                       if (!err.isEmpty()) {
                           m_lastError = err;
                           if (m_waitBackoff) {
                               m_waitBackoff->start(nextLongPollBackoffMs(m_waitTries));
                               ++m_waitTries;
                           }
                           return;
                       }
                       m_waitTries = 0; // 仅在长轮询成功回包后归零退避计数
                       if (cursor > m_state.cursor) {
                           reconcile(); // 服务端有变更：立即对账（幂等 pull）
                       } else {
                           kickLongPoll(); // 无变更：原地重挂
                       }
                   });
}

void SyncModule::pushDesktopNoticeToMobile(const QString &title, const QString &body)
{
    if (!active() || !m_client)
        return;
    const QString url = serverUrl();
    const QString token = Settings::instance().syncToken();
    if (url.isEmpty() || token.isEmpty())
        return;
    const QString rawUuid = QUuid::createUuid().toString(QUuid::Id128).left(16);
    const QString noticeId = QStringLiteral("desk-") + rawUuid;
    const QString cleanTitle = title.trimmed().left(200);
    const QString cleanBody = body.trimmed().left(4000);
    if (cleanTitle.isEmpty())
        return;

    bool encrypted = false;
    QString wireTitle = cleanTitle;
    QString wireBody = cleanBody;
    if (m_e2eeKey.size() == e2ee::kKeyBytes) {
        const QString encT = e2ee::encryptEnvelope(
            m_e2eeKey, cleanTitle.toUtf8(),
            QByteArrayLiteral("relay-req:") + noticeId.toUtf8());
        const QString encB = e2ee::encryptEnvelope(
            m_e2eeKey, cleanBody.toUtf8(),
            QByteArrayLiteral("relay-res:") + noticeId.toUtf8());
        if (!encT.isEmpty() && !encB.isEmpty()) {
            wireTitle = encT;
            wireBody = encB;
            encrypted = true;
        }
    }
    m_client->relayPushNotice(url, token, noticeId, wireTitle, wireBody, encrypted,
                              [](const QString &err) {
                                  if (!err.isEmpty())
                                      qWarning("SyncModule: 离桌通知推手机失败：%s", qPrintable(err));
                              });
}

void SyncModule::handleAuthLost()
{
    // token 失效（设备被吊销/改密吊销会话）：清凭据引导重登；镜像保留
    //（同账号重登后镜像仍然成立，续同步不重推）。
    // 主动登出走 syncLogout 自清凭据（logout 回调独立，不经本路径，无弹窗）；
    // 本路径仅覆盖 pull/push/wait 被动感知到的失效。
    Settings::instance().setSyncToken(QString());
    Settings::instance().setSyncDeviceId(0);
    m_lastError = syncAuthLostMessage(); // 协议 v1.2 契约文案，与弹窗同源
    // 去重护栏：三路 401 同拍可达（收尾/长轮询互撞），弹窗只触发一次；
    // 复位点 = login/register 写凭据处 + syncLogout 清凭据处。改密回调虽
    // 也写 token，但失效后 ini token 已空、改密入口先判「未登录」挡下，
    // 复写前必经重登，故无需复位
    if (m_authLostPrompted)
        return;
    m_authLostPrompted = true;
    if (m_services && m_services->syncAuthLostPrompt)
        m_services->syncAuthLostPrompt();
}

void SyncModule::updateFileBaseline()
{
    m_lastFileHash = fileFingerprint();
}

QString SyncModule::statusLine() const
{
    const Settings &s = Settings::instance();
    if (!s.syncEnabled())
        return QStringLiteral("同步未开启");
    if (serverUrl().isEmpty())
        return QStringLiteral("请填写服务器地址");
    if (s.syncToken().isEmpty())
        return m_lastError.isEmpty()
                   ? QStringLiteral("未登录（下方输入账号登录）")
                   : QStringLiteral("未登录 · %1").arg(m_lastError);
    const QString e2eeTag = m_e2eeKey.size() == e2ee::kKeyBytes
                                ? QStringLiteral(" · E2EE 已开启")
                                : QString();
    const QString base = QStringLiteral("上次同步 %1 · 游标 %2 · 待推 %3%4")
                             .arg(m_lastSyncOk.isValid()
                                      ? m_lastSyncOk.toString(QStringLiteral("HH:mm"))
                                      : QStringLiteral("未完成"))
                             .arg(m_state.cursor)
                             .arg(m_state.pending.size())
                             .arg(e2eeTag);
    return m_lastError.isEmpty() ? base : QStringLiteral("%1 · %2").arg(base, m_lastError);
}

} // namespace goodybox
