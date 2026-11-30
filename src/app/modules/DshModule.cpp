#include "DshModule.h"

#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QFileSystemWatcher>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

#include "../AppServices.h"
#include "core/hotkey/GlobalHotKey.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "dsh/DshProvision.h"
#include "ui/dsh/DshBallLogic.h"
#include "ui/dsh/DshFloatingBall.h"
#include "ui/dsh/DshSetupWizard.h"

namespace poptools {

namespace {

// 数据目录口径唯一出口 core/paths/Paths.h（P1-1 收口，原本地 dataRoot/dshDir/
// desktopHome 助手已收编）；QStandardPaths 仅剩 GenericDataLocation（安装位）

// dsh 官方桌面端（T-078）：Electron 应用自带 host/更新/账号，主界面即它本体。
// electron-builder NSIS 默认 per-user 安装位；未安装返回空（openChat 进安装向导）
QString dshDesktopExe()
{
    return dshDesktopExePath(
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
}

// 桌面集成预置（patch/人格/工作区/调度/迁移）已拆至 modules/dsh/DshProvision
//（P1-2：本模块只留唤起/球/心跳/摘要监听，init 调 DshProvision::ensureDesktopIntegration）

} // namespace

// 仅作 QObject 接线中枢；子对象经父子关系随模块析构
DshModule::DshModule(QObject *parent)
    : QObject(parent)
{
}

void DshModule::init(AppServices &services)
{
    m_services = &services;

    // 呼出热键（注册失败由组合根统一气泡告知）
    const quint32 hkVk = Settings::instance().dshHotKeyVk();
    const quint32 hkMods = Settings::instance().dshHotKeyModifiers();
    services.registerHotKey(hkVk, hkMods, [this] {
        // 热键回调在 GlobalHotKey 原生事件过滤器栈中直发——GUI 操作延迟到
        // 事件循环（PinModule/CaptureModule singleShot 先例）
        QTimer::singleShot(0, QCoreApplication::instance(), [this] { openChat(); });
    });

    services.dshOpenChat = [this] { openChat(); };

    // T-067：工作摘要查询槽（桌面日历消费）——路径即存在性，内容由消费方读。
    // 文件约定路径 dsh/daily|monthly/，M2 起 dsh 定时任务经 MCP 桥写入续命
    services.dshDailyDigestPath = [](int y, int m, int d) {
        const QDate date(y, m, d);
        if (!date.isValid())
            return QString();
        const QString p = Paths::digestDir() + QStringLiteral("/daily/")
                          + date.toString(QStringLiteral("yyyy-MM-dd"))
                          + QStringLiteral(".md");
        return QFile::exists(p) ? p : QString();
    };
    services.dshMonthlyDigestPath = [](int y, int m) {
        const QDate date(y, m, 1); // 日取 1 仅校验年月合法
        if (!date.isValid())
            return QString();
        const QString p = Paths::digestDir() + QStringLiteral("/monthly/")
                          + date.toString(QStringLiteral("yyyy-MM"))
                          + QStringLiteral(".md");
        return QFile::exists(p) ? p : QString();
    };

    // T-078 M1：桌面端集成预置（patch/人格/工作区/调度/迁移，P1-2 拆至
    // DshProvision） + 心跳监听 + 悬浮球
    DshProvision::ensureDesktopIntegration();
    ensureHeartbeatWatcher();
    applyBallSettings();

    connect(&services, &AppServices::settingsChanged, this, [this] { applyBallSettings(); });
}

// 退出前收口：能力槽撤销防悬垂
void DshModule::shutdown()
{
    if (m_services)
        m_services->dshOpenChat = nullptr;
}

// MCP 心跳 → 悬浮球呼吸（T-074 M2.5）：dsh agent 每次调用 GoodyBox 工具，
// poptools_mcp_server 触碰 mcp.heartbeat；10s 无心跳回静默。桌面端形态下
// 该链路不变（mcp_server 数据目录与 GoodyBox 同源）
void DshModule::ensureHeartbeatWatcher()
{
    const QString root = Paths::dataRoot();
    auto *hbWatcher = new QFileSystemWatcher(this);
    if (QDir(root).exists())
        hbWatcher->addPath(root);
    auto *revert = new QTimer(this);
    revert->setSingleShot(true);
    revert->setInterval(10 * 1000);
    connect(revert, &QTimer::timeout, this, [this] {
        m_working = false;
        emit workingChanged(false);
    });
    connect(hbWatcher, &QFileSystemWatcher::directoryChanged, this,
            [this, revert, root](const QString &) {
                if (!QFileInfo::exists(root + QStringLiteral("/mcp.heartbeat")))
                    return;
                QFile::remove(root + QStringLiteral("/mcp.heartbeat"));
                if (!m_working) {
                    m_working = true;
                    emit workingChanged(true);
                }
                revert->start();
            });

    // 日报/月报落盘 → 摘要缓存刷新（T-083 修复「有记录」不出现）：dsh agent
    // 在独立进程写 dsh/daily|monthly，无跨进程通知；QFileSystemWatcher 非递归，
    // 直接监听叶子目录，防抖 500ms 后广播 dshSummariesChanged（CalendarModule
    // 接线 → refreshSummaries(true) 全量重建）
    auto *digestWatcher = new QFileSystemWatcher(this);
    for (const QString &sub : {QStringLiteral("daily"), QStringLiteral("monthly")}) {
        const QString dir = Paths::digestDir() + QStringLiteral("/") + sub;
        QDir().mkpath(dir);
        digestWatcher->addPath(dir);
    }
    auto *digestDebounce = new QTimer(this);
    digestDebounce->setSingleShot(true);
    digestDebounce->setInterval(500);
    connect(digestWatcher, &QFileSystemWatcher::directoryChanged, this,
            [digestDebounce] { digestDebounce->start(); });
    connect(digestDebounce, &QTimer::timeout, this, [this] {
        if (m_services)
            emit m_services->dshSummariesChanged();
    });
}

// ---- 桌面悬浮球 ----

// 懒建（幂等）：接线单击唤起桌面端、拖动位置持久化、工作呼吸光效
void DshModule::ensureBall()
{
    if (m_ball)
        return;
    m_ball = new DshFloatingBall();
    m_ball->applySavedPosition();
    connect(m_ball, &DshFloatingBall::clicked, this, [this] { openChat(); });
    connect(m_ball, &DshFloatingBall::positionChanged, this,
            [](const QPoint &pos) {
                Settings::instance().setDshBallPos(
                    dshball::ballPosToString(pos));
            });
    connect(this, &DshModule::workingChanged, m_ball, &DshFloatingBall::setWorking);
    // 球建时若已在工作态，立即同步呼吸光效
    m_ball->setWorking(m_working);
    connect(m_ball, &QObject::destroyed, this, [this] { m_ball = nullptr; });
}

// 开关重应用（init 与 settingsChanged 共用）：开=建+显示；关=销毁球。
// 桌面端是独立应用（GoodyBox 无窗口可见性耦合），球常显
void DshModule::applyBallSettings()
{
    if (Settings::instance().dshBallEnabled()) {
        ensureBall();
        m_ball->applySavedPosition();
        m_ball->show();
    } else if (m_ball) {
        m_ball->deleteLater(); // 关闭=销毁
        m_ball = nullptr;
    }
}

// 唯一唤起点：官方桌面端启动/前置（T-078 M1）。桌面端自带 single-instance
// 锁（第二实例把 second-instance 信号发给首实例后退出，首实例聚焦主窗），
// 已在跑时再启动一次即等价于「前置」。未安装 → 安装向导（T-083：查源→
// 下载→校验→静默装→自动启动，全自动免确认）
void DshModule::openChat()
{
    const QString exe = dshDesktopExe();
    if (!exe.isEmpty() && QFileInfo::exists(exe)) {
        if (!QProcess::startDetached(exe, {}))
            QMessageBox::warning(nullptr, QStringLiteral("DeepSeek Harness"),
                                 QStringLiteral("桌面端启动失败，请手动运行：\n%1").arg(exe));
        return;
    }
    DshSetupWizard::ensureShown(exe);
}

} // namespace poptools
