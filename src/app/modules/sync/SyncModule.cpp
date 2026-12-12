#include "SyncModule.h"

#include "app/AppServices.h"
#include "core/calendar/CalendarSettings.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "core/sync/SyncEngine.h"
#include "SyncClient.h" // 同目录（modules/sync/）

#include <QCryptographicHash>
#include <QDebug>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QSslCertificate>
#include <QSysInfo>
#include <QTimer>

namespace goodybox {

namespace {
constexpr int kReconcileIntervalMs = 5 * 60 * 1000; // 兜底定时对账（长轮询安全网）
constexpr int kProbeIntervalMs = 30 * 60 * 1000;    // 状态探针间隔（§2.4，见 init 装配）
constexpr int kWatchDebounceMs = 300;
constexpr int kPushDebounceMs = 3000;
constexpr int kStartupDelayMs = 8000;               // 启动首拉（红线 6 避让）
constexpr int kPullPageSize = 200;
constexpr int kWaitBackoffMaxMs = 60 * 1000;        // 唤醒通道退避封顶（≠对账通道
                                                    // 冷却 nextReconcileBackoffMs）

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
    m_state = SyncState::load();
    m_lastFileHash = fileFingerprint();

    // 钉扎 CA（协议 §6）：设置页指定路径优先，缺省 dataRoot/sync/ca.crt；
    // 文件缺失不阻断（https 对自签服务端必然握手失败，状态行报错引导）
    QString caPath = Settings::instance().syncCaCertPath();
    if (caPath.isEmpty())
        caPath = Paths::syncDir() + QStringLiteral("/ca.crt");
    const QList<QSslCertificate> cas = QSslCertificate::fromPath(caPath, QSsl::Pem);
    if (!cas.isEmpty())
        m_client->setCaCertificates(cas);
    else
        qWarning("SyncModule: CA 证书未找到（%s），https 同步不可用",
                 qPrintable(caPath));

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

    // 设置变更广播：开关/地址变更即时启停（m_hub 作上下文，亡则自动断）
    QObject::connect(&services, &AppServices::settingsChanged, m_hub,
            [this] { applyEnabledState(false); });

    // ---- 能力槽发布（设置页三弹窗与状态行消费）----
    services.syncNow = [this] { reconcile(); };
    services.syncStatusLine = [this] { return statusLine(); };
    services.syncLogin = [this](const QString &user, const QString &pass,
                                const std::function<void(const QString &)> &done) {
        const QString url = serverUrl();
        if (user.isEmpty() || pass.isEmpty()) {
            done(QStringLiteral("请填写用户名与密码"));
            return;
        }
        if (url.isEmpty()) {
            done(QStringLiteral("请先填写服务器地址"));
            return;
        }
        m_client->login(url, user, pass, deviceName(),
                        [this, user, done](const QString &err, const QString &token,
                                           qint64 deviceId) {
                            Settings &s = Settings::instance();
                            if (err.isEmpty()) {
                                // 换账号护栏：镜像属于上个账号，清掉重对
                                if (!s.syncUsername().isEmpty()
                                    && s.syncUsername() != user
                                    && (!s.syncToken().isEmpty()
                                        || !m_state.items.isEmpty()))
                                    m_state.clear();
                                s.setSyncUsername(user);
                                s.setSyncToken(token);
                                s.setSyncDeviceId(deviceId);
                                m_lastError.clear();
                                m_authLostPrompted = false; // 重登成功：401 弹窗
                                                            // 护栏复位（下次失效可再弹）
                                resetReconcileBackoff(); // 登录成功：对账退避归零
                            } else {
                                m_lastError = err;
                            }
                            done(err);
                        });
    };
    services.syncRegister = [this](const QString &user, const QString &pass,
                                   const QString &invite,
                                   const std::function<void(const QString &)> &done) {
        const QString url = serverUrl();
        if (user.isEmpty() || pass.isEmpty()) {
            done(QStringLiteral("请填写用户名与密码"));
            return;
        }
        if (url.isEmpty()) {
            done(QStringLiteral("请先填写服务器地址"));
            return;
        }
        m_client->registerUser(url, user, pass, invite, deviceName(),
                               [this, user, done](const QString &err,
                                                  const QString &token,
                                                  qint64 deviceId) {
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
                                       m_authLostPrompted = false; // 同登录：护栏复位
                                       resetReconcileBackoff(); // 注册即登录：退避归零
                                   } else {
                                       m_lastError = err;
                                   }
                                   done(err);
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
        m_services = nullptr;
    }
    delete m_hub; // 级联销毁 client/timers/watcher；挂 hub 的连接自动断
    m_hub = nullptr;
    m_client = nullptr;
    m_watcher = nullptr;
    m_reconcileTimer = nullptr;
    m_probeTimer = nullptr;
    m_watchDebounce = nullptr;
    m_pushDebounce = nullptr;
    m_waitBackoff = nullptr;
    m_reconcileBackoff = nullptr;
}

// 开关语义（需求书回归红线：关 = 行为与无此功能一致）——定时器/监听全停，
// 在飞一轮对账让它自然结束（finishCycle 后不再排下一轮/不再挂长轮询）
void SyncModule::applyEnabledState(bool startupKick)
{
    if (active()) {
        const bool wasActive = m_reconcileTimer && m_reconcileTimer->isActive();
        if (!wasActive && m_reconcileTimer)
            m_reconcileTimer->start();
        if (!wasActive && m_probeTimer)
            m_probeTimer->start(); // 30 分钟探针随兜底对账同拍启停（§2.4）
        if (!wasActive)
            resetReconcileBackoff(); // 关→开/重登：对账退避归零（不跨开关周期）
        if (startupKick && !m_startupPulled) {
            m_startupPulled = true; // 启动首拉只排一次（关→开不算启动）
            QTimer::singleShot(kStartupDelayMs, m_hub, [this] { reconcile(); });
        } else if (!startupKick && !wasActive) {
            // 非启动路径由关转开（登录成功/开关打开）：立即对账一轮，
            // 不等 5 分钟拍
            scheduleReconcile();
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
                       // ② 远端应用判据（镜像 LWW + 无基线条目服务端权威）逐页累积
                       m_remoteAccum += applyRemoteChanges(m_state, changes);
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
                       const QString token2 = Settings::instance().syncToken();
                       m_client->push(serverUrl(), token2, batch,
                                      [this, batch](const QString &perr,
                                                    const QVector<bool> &applied,
                                                    qint64 pcursor) {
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
                                          commitPushResults(m_state, batch, applied);
                                          if (pcursor > m_state.cursor)
                                              m_state.cursor = pcursor;
                                          finishCycle(true);
                                      });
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
}

// 长轮询（T-132）：单飞挂 /sync/wait；被唤醒且游标推进 → 立即对账；无变更
// → 原地重挂（服务端挂起 ≤25s，空闲态循环周期即 25s）；失败 → 指数退避重挂
void SyncModule::kickLongPoll()
{
    if (!m_services || !m_hub || !active() || m_waitInFlight || m_busy)
        return;
    m_waitInFlight = true;
    m_waitBackoffMs = 5000; // 成功路径归零退避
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
                               m_waitBackoff->start(m_waitBackoffMs);
                               m_waitBackoffMs = qMin(m_waitBackoffMs * 2,
                                                      kWaitBackoffMaxMs);
                           }
                           return;
                       }
                       if (cursor > m_state.cursor) {
                           reconcile(); // 服务端有变更：立即对账（幂等 pull）
                       } else {
                           kickLongPoll(); // 无变更：原地重挂
                       }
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
    const QString base = QStringLiteral("上次同步 %1 · 游标 %2 · 待推 %3")
                             .arg(m_lastSyncOk.isValid()
                                      ? m_lastSyncOk.toString(QStringLiteral("HH:mm"))
                                      : QStringLiteral("未完成"))
                             .arg(m_state.cursor)
                             .arg(m_state.pending.size());
    return m_lastError.isEmpty() ? base : QStringLiteral("%1 · %2").arg(base, m_lastError);
}

} // namespace goodybox
