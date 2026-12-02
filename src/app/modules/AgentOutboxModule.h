#pragma once

#include "../IFeatureModule.h"

#include <QDate>
#include <QObject>

class QFileSystemWatcher;
class QTimer;

namespace goodybox {

// ============================================================
// agent 发件箱模块（T-108 M2，蓝图 §3.1 形状沿用）：GAH 家 outbox/ 目录
// watcher（QFileSystemWatcher+防抖）——agent 写「需要用户知道的事」（一事
// 一文件），本模块节流派发→托盘气泡→移 outbox/sent/ 台账（「确认送达才算
// 发出」语义）。节流=安静时段/日上限（ini 键 agent/*，设置页键卡随 M3）。
// 死信角标本体在 AgentInboxModule（计数源），组合根槽接线。
// ============================================================
class AgentOutboxModule : public QObject, public IFeatureModule
{
    Q_OBJECT
public:
    explicit AgentOutboxModule(QObject *parent = nullptr);
    QString id() const override { return QStringLiteral("agentOutbox"); }
    void init(AppServices &services) override;
    void shutdown() override;

private:
    void processOutbox();        // 派发一拍：可通知即发+移 sent；安静期留待重查
    void queueOutboxCheck();     // 防抖踢一拍

    AppServices *m_services = nullptr;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_debounce = nullptr;  // 500ms 防抖（摘要 watcher 同型）
    QTimer *m_retryTimer = nullptr; // 安静期/上限满时 60s 重查
    int m_sentToday = 0;           // 今日已发计数（进程内；跨次启动清零，v1 口径）
    QDate m_sentDay;               // 计数归属日（跨日自动清零）
};

} // namespace goodybox
