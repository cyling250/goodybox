#pragma once

#include "../IFeatureModule.h"

#include <QObject>

class QTimer; // 全局前向声明（命名空间内声明会变成 goodybox::QTimer）

namespace goodybox {

// ============================================================
// DeepSeek Harness 后台服务模块（T-078 M1 桌面端形态）：
//   * 主界面 = dsh 官方 Electron 桌面端（独立应用，自带 host/更新/账号），
//     本模块只负责「唤起」：Ctrl+G 热键/设置页 → 启动或前置桌面端进程；
//     未安装时唤起安装向导（T-083：查源→下载→校验→静默装→自动启动）；
//   * 桌面集成预置（init 一次性）拆至 modules/dsh/DshProvision（P1-2）：
//     patch/人格/工作区/调度四预置与 goody 数据迁移，本模块只调用；
//   * 日历工作摘要查询槽（dsh/daily、dsh/monthly 文件约定路径，
//     M2 起 dsh 定时任务经 MCP 桥写入续命）+ 摘要落盘监听广播。
//   * T-089 批注追加：桌面端保活——GoodyBox 启动后 3s 后台拉起桌面端 +
//     60s 看门狗断活补拉（三条托管定时任务的执行宿主是桌面端，不在则
//     任务全部停摆；开关 dsh/desktopKeepAlive 默认开）。注意与预置链的
//     配合：init 先 ensureDesktopIntegration（桌面端不在跑时同步 schedule）
//     再延迟拉起，首启顺序天然正确。T-093 批注（2026-12-01）：看门狗只认
//     我们安装位的实例（用户自装的同名 Harness 不算在跑）；GoodyBox 退出
//     时连带退出我们安装位的桌面端与 mcp-server（shutdown 连带收口，
//     用户自装的另一份不碰）
//
// 「删球留热键」裁决（用户 2026-11-30）：DshFloatingBall/呼吸光效/MCP
// 心跳消费整体退役（热键由 Ctrl+Alt+G 收简为 Ctrl+G）；mcp.heartbeat
// 键写入仍属 MCP 协议（pin），只是无进程内消费方。
// ============================================================
class DshModule : public QObject, public IFeatureModule
{
    Q_OBJECT
public:
    explicit DshModule(QObject *parent = nullptr);
    QString id() const override { return QStringLiteral("dsh"); }
    void init(AppServices &services) override;
    void shutdown() override;

private:
    void ensureDigestWatcher();      // 日报/月报落盘监听 → dshSummariesChanged
    void openChat();                 // 唯一唤起点：启动/前置桌面端进程
    // 保活看门狗一拍（T-089 批注）：开关开 + 桌面端已装 + 进程不在 → 后台
    // 静默拉起（未安装绝不弹向导，防开机骚扰）
    void keepDesktopAlive();

    AppServices *m_services = nullptr;
    QTimer *m_keepAliveTimer = nullptr; // 60s 周期断活补拉（parent=this）
};

} // namespace goodybox
