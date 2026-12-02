#pragma once

#include "../IFeatureModule.h"

#include <QObject>

class QNetworkAccessManager; // 全局前向声明（命名空间内声明会变成 goodybox:: 前缀）
class QProcess;              // 同上
class QTimer;                // 同上

namespace goodybox {

// ============================================================
// DeepSeek Harness 后台服务模块（T-104 网页版形态；T-078 桌面端形态退役：
// 2026-12-01 晚 D:\dsh 内部运行时被清致桌面端 worker 插件图失效，用户裁决
// 「无需非要桌面 DSH，网页 DSH 也可以，功能别损失」）：
//   * 主界面 = dsh CLI 网页版（tools/node + tools/dsh，`bin.js web`，
//     DSH_HOME=Paths::dshHome() 托管家注入），浏览器访问带 token 本机地址；
//     本模块持有 sidecar QProcess（父死子活，退出显式收口），捕获 stdout
//     中带 token 的 URL——Ctrl+G/设置页唤起 = 在跑则直接开浏览器，不在则
//     拉起后 URL 就绪时自动打开；未部署（无 tools 树）静默告警不弹窗；
//   * 托管预置（init 一次性）在 modules/dsh/DshProvision（P1-2）：
//     patch/人格/工作区/调度与迁移，本模块只调用；
//   * 日历工作摘要查询槽（dsh/daily、dsh/monthly 文件约定路径，
//     定时任务经 MCP 桥写入续命）+ 摘要落盘监听广播。
//   * T-089 批注保活沿袭（宿主换 sidecar）：GoodyBox 启动 3s 后台拉起 +
//     60s 看门狗断活补拉（三条托管定时任务的执行宿主是 DSH 进程，不在则
//     任务全部停摆；开关 dsh/desktopKeepAlive 默认开）。看门狗静默补拉
//     恒带 --no-open，浏览器只经 openChat 的 URL 路径打开。GoodyBox 退出
//     时连带退出我们 tools 树的 sidecar 与 mcp-server（shutdown 收口）；
//     桌面端 exe 不再拉起，遗留运行中的安装位实例仍按 T-093 契约收口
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
    void openChat();                 // 唯一唤起点：开浏览器到网页 DSH
    void ensureWebDsh();             // sidecar 在跑则无事，否则静默拉起
    // 保活看门狗一拍（T-089 批注）：开关开 + 运行时已部署 + 进程不在 → 后台
    // 静默拉起（恒 --no-open，浏览器只走 openChat 的 URL 路径）
    void keepWebAlive();
    // 会话清隐（T-104 追加，2026-12-02 用户裁决）：每拍把上一轮托管投递的
    // 会话经网关 workspace/archiveSession 归档——agent 无删/归会话工具
    //（转录实锤），prompt 指令不可执行；归档=从工作区列表消失、日志保留
    void prunePreviousRunSessions();

    AppServices *m_services = nullptr;
    QTimer *m_keepAliveTimer = nullptr; // 60s 周期断活补拉（parent=this）
    QProcess *m_webDsh = nullptr;       // 网页 DSH sidecar（parent=this；
                                        // 父死子活，退出经 shutdownOurWebDsh 收口）
    QString m_webUrl;                   // 带 token 的本机地址（stdout 捕获）
    bool m_openWhenReady = false;       // 唤起请求先于 URL 就绪（捕获后补开）
    QNetworkAccessManager *m_webNam = nullptr; // 网关调用（async，parent=this；
                                        // 自带 CookieJar 承接 token 换来的会话 cookie）
    bool m_webAuthed = false;           // cookie 是否已就绪（401/重启后重换）
};

} // namespace goodybox
