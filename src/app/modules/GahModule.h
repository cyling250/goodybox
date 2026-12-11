#pragma once

#include "../IFeatureModule.h"

#include <QObject>

class QNetworkAccessManager; // 全局前向声明（命名空间内声明会变成 goodybox:: 前缀）
class QProcess;              // 同上
class QTimer;                // 同上

namespace goodybox {

// DSH 清场一次性判定（批4 抽纯函数，单测与 init 共用；CaptureHistoryJob.h
// 头部 inline 纯函数先例）：完成标记（dataRoot/dsh-sweep-done）已存在 →
// 跳过本轮扫描（清场目标 @deepseek-ai 已绝迹，清完一次即永久免扫）；缺失
// → 执行扫描。标记写入失败不阻断——文件缺失时本判定自然回到「扫」，下次
// 启动重扫
inline bool dshSweepNeeded(bool markerExists)
{
    return !markerExists;
}

// ============================================================
// GAH 宿主模块（T-108 M0 行走骨架；蓝图 docs/design/20261202-agent-harness-
// blueprint.md）：拉起/保活我们的自研智能体侧车 gah/（Node/TS，代码大量照抄
// DshModule 现成实现）——
//   * GoodyBox 启动 3s 后台拉起 + 60s 看门狗断活补拉/孤儿收口（pidfile 认领，
//     对齐 DshModule 快照认亲思路；开关暂无设置键，M0 常开）；
//   * stdout 捕获「gah gateway: <url>?token=<t>」行得网关地址（DSH web 先例）；
//   * 探针自检（GOODYBOX_PROBE=1）：网关就绪后 wake 一声（M0 验收演示——
//     收件表语义的 GAH 侧是 durable wake 队列，这里塞一条事件），5s 轮询
//     feed 等回复，托盘气泡呈现（notify 槽现成）；
//   * 退出连带收口自家 sidecar（JSONL 追加式存储，强杀安全）。
// 与 DSH 并存纪律（蓝图 §7.6）：GAH 家目录 %LOCALAPPDATA%/GoodyBox/gah 独立；
// node 用系统 PATH（≥24）——刻意避开 tools/node，防 dshWebRunning 的全路径
// 快照把 GAH 进程误判成 DSH 在跑、跳过补拉。打包分发随 M3。
// ============================================================
class GahModule : public QObject, public IFeatureModule
{
    Q_OBJECT
public:
    explicit GahModule(QObject *parent = nullptr);
    QString id() const override { return QStringLiteral("gah"); }
    void init(AppServices &services) override;
    void shutdown() override;

private:
    void ensureGah();          // sidecar 在跑则无事，孤儿收口，否则静默拉起
    void seedCliSkillDoc();    // T-138：goodybox-cli 技能文档种子（仅缺才建）
    void keepAlive();          // 60s 看门狗一拍 = ensureGah（开关守卫在首行）
    void shutdownSidecar();    // 收口侧车（设置开关关停与模块退出共用）
    void revokeSlots();        // 撤销五个 AppServices 槽（仅 shutdown 反装配路径，R5-08）
    void migrateProviderFromIni(); // T-120：INI 旧 API 键一次性迁入 config.json provider 节
    void writeUiThemeFile();       // T-139：GAH 网页主题（颜色模式+方向 accent）落 ui-theme.json
    void openGatewayView(const QString &view); // 带参直达网页栏目（?view=，跳转卡用）
    void ensureDigestWatcher(); // 工作摘要落盘监听（自 DshModule 移植，M3 接管）
    QString queueSummary();     // 收件队列/排定/待确认摘要（读 GAH home 小文件，30s 缓存）
    void sendProbeWake();      // 探针：网关就绪后塞一条事件（M0 验收演示）
    void startProbePolling();  // 5s 轮询 feed 等本轮 run 出结果
    void pollFeed();           // 拉一次 /feed，找本轮 run-finished/run-error

    AppServices *m_services = nullptr;
    QTimer *m_keepAliveTimer = nullptr;  // 60s 周期断活补拉（parent=this）
    bool m_shuttingDown = false;         // T-118 追加：反装配闸——禁一切补拉
    QProcess *m_gah = nullptr;           // GAH sidecar（parent=this）
    QString m_gatewayUrl;                // 带 token 的网关地址（stdout 捕获）
    bool m_openWhenReady = false;        // 唤起请求先于 URL 就绪（捕获后补开）
    QString m_pendingView;               // 直达栏目先于 URL 就绪（捕获后补开，T-120）
    bool m_probeWakePending = false;     // 探针模式：URL 就绪后补发 wake
    QNetworkAccessManager *m_nam = nullptr;
    QString m_probeRunId;                // 探针 wake 对应的 run（feed 轮询匹配用）
    int m_probePollsLeft = 0;            // 剩余轮询次数（5s 一拍，约 90s 上限）
    QString m_summaryCache;              // 队列摘要缓存（1s 状态行轮询 → 30s 实读）
    qint64 m_summaryAtMs = 0;            // 缓存时刻
};

} // namespace goodybox
