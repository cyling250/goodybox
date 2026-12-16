#pragma once

#include "app/IFeatureModule.h"
#include "core/sync/SyncState.h"

#include <QByteArray>
#include <QDateTime>
#include <QSet>
#include <QVector>
#include <functional> // 登录/注册回包共用签名（done 回调，D4 去重抽并）

class QFileSystemWatcher;
class QObject;
class QTimer;

namespace goodybox {

class AppServices;
class SyncClient;

// ============================================================
// 待办云同步模块（T-130 初版 / T-132 策略升级，需求书 §6；协议真源
// server/docs/protocol.md）。
//
// 装配式模块（模块非 QObject：成员 QObject 挂 m_hub 生命周期锚，shutdown
// 统一销毁）。对账节奏：
//   * 启动后 8s 首拉（避开启动路径，红线 6）；
//   * 本地变更检测 = calendar 目录 QFileSystemWatcher（tasks.json 是全部
//     写者的必经之路）→ 300ms 合并 → 内容指纹比对 → 3s 防抖 → 对账；
//   * 长轮询 /sync/wait：每轮对账收尾后挂单（服务端 ≤25s，同账号 push 即
//     唤醒）——A 机变更秒级传导到 B 机；失败指数退避重挂（5s→60s 封顶），
//     5 分钟定时器降级为兜底安全网；
//   * 30 分钟状态探针（设计 §2.4）：业务请求过服务端即隐式校验 token，
//     探针=一次普通对账，兜住零变更期服务端改密/吊销的感知空洞；
//   * 失败静默，等下轮重试（离线不打扰）：对账网络失败按 30s→1min→2min
//     →5min 封顶退避（§2.5）；401 清 token 门控，不退避。
//
// 对账 = 检测（两段式：有基线盖 pending，无基线待定性）→ 分页 pull →
// applyRemoteChanges（无基线条目服务端权威覆盖，修「A 老版本以本地为准」
// 缺陷）→ finalizeUnbaselined（仍无基线 = 本地真新）→ calendarSyncApply
// 逐条合并进任务库 → buildPushBatch → push → commit → state 落盘。
// 读写任务库一律经 AppServices 的 calendarSyncPrepare/calendarSyncApply
//（CalendarModule 发布），不旁路直写 tasks.json。
// ============================================================
class SyncModule : public IFeatureModule
{
public:
    QString id() const override { return QStringLiteral("sync"); }
    void init(AppServices &services) override;
    void shutdown() override;

private:
    void applyEnabledState(bool startupKick); // 开关语义：启停定时器/监听
    void scheduleReconcile();                 // 3s 防抖入口（本地变更触发）
    void reconcile();                         // 对账主流程（单飞护栏）
    void startPull();                         // 分页拉取循环（异步链）
    void finishCycle(bool ok);                // 收尾：状态/落盘/补跑/重挂长轮询
    void resetReconcileBackoff();             // 对账退避复位（计数归零+停冷却表）
    void kickLongPoll();                      // 挂 /sync/wait（单飞 + 退避重挂）
    void handleAuthLost();                    // 401 → 清 token 引导重登
    // 登录/注册入参护栏（D4 去重抽并）：返回需直接回传 UI 的错误文案，空串=通过
    QString authRequestError(const QString &url, const QString &user,
                             const QString &pass) const;
    // 登录/注册成功回包共用（D4 去重抽并）：换账号护栏+三 setter+401 弹窗
    // 护栏复位+对账退避归零，err 原样回传 done
    void handleAuthSuccess(const QString &user, const QString &err,
                           const QString &token, qint64 deviceId,
                           const std::function<void(const QString &)> &done);
    void updateFileBaseline();                // 重取 tasks.json 指纹（自写消触）
    QString statusLine() const;
    QString serverUrl() const;                // 归一（trim + 去尾斜杠）
    QString deviceName() const;
    bool active() const;                      // 开关+凭据+地址齐备

    AppServices *m_services = nullptr;
    QObject *m_hub = nullptr;            // 成员 QObject 生命周期锚（shutdown 删）
    SyncClient *m_client = nullptr;
    QTimer *m_reconcileTimer = nullptr;  // 5 分钟兜底对账（长轮询的安全网）
    QTimer *m_probeTimer = nullptr;      // 30 分钟状态探针（§2.4，探针=普通对账）
    QTimer *m_watchDebounce = nullptr;   // 目录事件 300ms 合并
    QTimer *m_pushDebounce = nullptr;    // 本地变更 3s 防抖（需求书 §6 节奏）
    QTimer *m_waitBackoff = nullptr;     // 长轮询失败退避重挂（单发，唤醒通道 5s→60s）
    QTimer *m_reconcileBackoff = nullptr; // 对账失败冷却（单发，对账通道 30s→1min
                                          // →2min→5min 封顶；401 不进，见 finishCycle）
    QFileSystemWatcher *m_watcher = nullptr;
    SyncState m_state;                   // 游标 + 镜像 + pending（state.json）
    QByteArray m_lastFileHash;           // tasks.json 内容指纹基准
    bool m_busy = false;                 // 对账单飞护栏（期间又脏 → 补跑一轮）
    bool m_kickAgain = false;
    bool m_startupPulled = false;        // 启动首拉只排一次
    bool m_waitInFlight = false;         // 长轮询单飞护栏
    bool m_authLostPrompted = false;     // 401 弹窗去重护栏（pull/push/wait 三路
                                         // 401 同拍可达只弹一次；重登成功/主动
                                         // 登出复位，见 handleAuthLost）
    int m_waitBackoffMs = 5000;          // 长轮询退避（成功归零）
    int m_reconcileTries = 0;            // 对账连续失败计数（成功/登录/激活归零）
    QString m_lastError;
    QDateTime m_lastSyncOk;
    QSet<QString> m_unbaselined;         // 跨页拉取期间暂存的无基线条目
    QVector<SyncItem> m_remoteAccum;     // 跨页拉取累积（applyRemoteChanges 产物）
};

} // namespace goodybox
