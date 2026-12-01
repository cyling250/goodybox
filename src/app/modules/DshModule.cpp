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
//（P1-2：本模块只留唤起/摘要监听，init 调 DshProvision::ensureDesktopIntegration）

} // namespace

// 仅作 QObject 接线中枢；子对象经父子关系随模块析构
DshModule::DshModule(QObject *parent)
    : QObject(parent)
{
}

void DshModule::init(AppServices &services)
{
    m_services = &services;

    // 呼出热键：Ctrl+G（用户 2026-11-30「删球留热键」裁决定死，无自定义 UI；
    // ini 遗留 dsh/hotkey* 键不再读。MOD_CONTROL=0x0002, VK_G=0x47）
    constexpr quint32 kDshHotKeyVk = 0x47;     // G
    constexpr quint32 kDshHotKeyMods = 0x0002; // MOD_CONTROL
    services.registerHotKey(kDshHotKeyVk, kDshHotKeyMods, [this] {
        // 热键回调在 GlobalHotKey 原生事件过滤器栈中直发——GUI 操作延迟到
        // 事件循环（PinModule/CaptureModule singleShot 先例）
        QTimer::singleShot(0, QCoreApplication::instance(), [this] { openChat(); });
    });

    services.dshOpenChat = [this] { openChat(); };

    // T-089：设置页「待办自动管理」开关切换 → 即时同步托管 schedule（桌面端
    // 运行中会静默跳过，下次 GoodyBox 启动补同步——既有预置纪律）
    services.dshSyncTodoAutoManage = [] {
        DshProvision::ensureScheduledTasksOnDisk(
            Settings::instance().dshTodoAutoManage());
    };
    // T-089 批注：设置页「桌面端随 GoodyBox 常驻」开关切换 → 立即启停看门狗
    //（开时顺手保活一拍，关掉的桌面端即刻拉起）
    services.dshSetDesktopKeepAlive = [this](bool on) {
        if (!m_keepAliveTimer)
            return;
        if (on) {
            m_keepAliveTimer->start();
            keepDesktopAlive();
        } else {
            m_keepAliveTimer->stop();
        }
    };

    // T-089 批注：桌面端保活——init 预置链跑完（桌面端不在跑时 schedule 三件套
    // 已同步落盘）再延迟 3s 首次拉起；60s 看门狗常驻断活补拉（开关默认开）。
    // 常驻轻定时器对齐日历秒时钟先例（红线 6：回调=进程快照毫秒级）
    if (!m_keepAliveTimer) {
        m_keepAliveTimer = new QTimer(this);
        m_keepAliveTimer->setInterval(60000);
        connect(m_keepAliveTimer, &QTimer::timeout, this,
                [this] { keepDesktopAlive(); });
    }
    if (Settings::instance().dshDesktopKeepAlive()) {
        m_keepAliveTimer->start();
        QTimer::singleShot(3000, this, [this] { keepDesktopAlive(); });
    }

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
    // DshProvision） + 摘要落盘监听
    DshProvision::ensureDesktopIntegration();
    ensureDigestWatcher();
}

// 退出前收口：能力槽撤销防悬垂；连带退出我们安装位的桌面端（T-093 批注，
// 2026-12-01 用户指示）。保活看门狗已停表且随本进程消亡——退出后不会有任何
// 机制复活桌面端；用户自装/另开的同名 Harness 不动（按安装位路径认亲）
void DshModule::shutdown()
{
    if (m_keepAliveTimer) {
        m_keepAliveTimer->stop(); // parent=this，本体随模块析构
        m_keepAliveTimer = nullptr;
    }
    if (m_services) {
        m_services->dshOpenChat = nullptr;
        m_services->dshSyncTodoAutoManage = nullptr; // T-089
        m_services->dshSetDesktopKeepAlive = nullptr; // T-089 批注
    }
    DshProvision::shutdownOurDesktop(QCoreApplication::applicationDirPath()
                                     + QStringLiteral("/goodybox_mcp_server.exe"));
}

// ---- 桌面端保活看门狗（T-089 批注，2026-11-30 用户拍板「随启动拉起+看门狗」）----

void DshModule::keepDesktopAlive()
{
    if (!Settings::instance().dshDesktopKeepAlive())
        return;
    // 只认我们安装位的实例（T-093 批注）：用户自装/另开的同名 Harness 不算
    // 在跑——否则看门狗误判已启动而跳过拉起，托管任务全停摆
    if (DshProvision::ourDesktopRunning())
        return; // 在跑：无事（进程快照 + 安装位路径比对，毫秒级）
    const QString exe = dshDesktopExe();
    if (exe.isEmpty() || !QFileInfo::exists(exe))
        return; // 未安装：静默跳过——绝不弹安装向导（防开机骚扰）
    if (QProcess::startDetached(exe, {}))
        qInfo("DshModule: 桌面端不在，看门狗已后台拉起");
    else
        qWarning("DshModule: 桌面端看门狗拉起失败：%s", qUtf8Printable(exe));
}

// 日报/月报落盘 → 摘要缓存刷新（T-083 修复「有记录」不出现）：dsh agent
// 在独立进程写 dsh/daily|monthly，无跨进程通知；QFileSystemWatcher 非递归，
// 直接监听叶子目录，防抖 500ms 后广播 dshSummariesChanged（CalendarModule
// 接线 → refreshSummaries(true) 全量重建）
void DshModule::ensureDigestWatcher()
{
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
