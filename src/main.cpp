#include <QApplication>
#include <QFont>
#include <QIcon>
#include <QMessageBox>
#include <QStyleFactory>
#include <QStyleHints>

#include "app/CrashReporter.h"
#include "app/MainWindow.h"

#ifdef Q_OS_WIN
#include <QWinEventNotifier>
#include <windows.h>
#endif

int main(int argc, char *argv[])
{
    // 崩溃自诊最先安装（早于 QApplication）：未处理异常/qFatal →
    // exe 旁 crash/ 落 MiniDump + 符号化栈日志
    goodybox::CrashReporter::install();

#ifdef Q_OS_WIN
    HANDLE quitEvent = nullptr; // --quit 接球面句柄（常驻实例创建，见下）
    bool doubleLaunch = false;  // T-118：互斥命中改到 QApplication 后弹窗（弹窗需 app）
#endif

#ifdef Q_OS_WIN
    // ---- 优雅退出 CLI（T-108 追加）：GoodyBox.exe --quit（/quit 同认）----
    // 调试换 exe 用（P-080 强杀红线的体面替代）：本进程不启 UI，向在跑
    // 实例发命名事件即退；实例侧 QWinEventNotifier 收到后 QApplication::
    // quit()——与托盘「退出」完全同链（~MainWindow 确定性反装配）。必须
    // 先于单实例互斥体处理，否则会被互斥体拦成「已在运行」弹窗
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QLatin1String("--quit") || arg == QLatin1String("/quit")) {
            HANDLE evt = OpenEventW(EVENT_MODIFY_STATE, FALSE,
                                    L"GoodyBox.GracefulQuit.Event");
            if (!evt) {
                MessageBoxW(nullptr, L"GoodyBox 未在运行。", L"GoodyBox",
                            MB_OK | MB_ICONINFORMATION);
                return 1;
            }
            SetEvent(evt);
            CloseHandle(evt);
            return 0;
        }
    }

    // 单实例守卫（T-074 M3）：dsh sidecar 绑定 127.0.0.1:3080，双实例第二份
    // 启动必然 EADDRINUSE 失败（实测）；命名互斥体在崩溃时由 OS 释放
    {
        HANDLE guard = CreateMutexW(nullptr, TRUE, L"GoodyBox.SingleInstance.Mutex");
        if (guard && GetLastError() == ERROR_ALREADY_EXISTS) {
            if (guard != INVALID_HANDLE_VALUE)
                ReleaseMutex(guard);
            // T-118：弹窗改到 QApplication 构造之后——此前在此处直接
            // QMessageBox::information 会 qFatal（Must construct a
            // QApplication before a QWidget），双实例误启直接崩掉
            doubleLaunch = true;
        } else {
            // 常驻实例接球面：auto-reset 命名事件（在 QWinEventNotifier 挂监听前
            // 到达的 SetEvent 不会丢——事件保持有信号态，挂监听即触发）
            quitEvent = CreateEventW(nullptr, FALSE, FALSE, L"GoodyBox.GracefulQuit.Event");
        }
    }
#endif

    QApplication app(argc, argv);
    // QStandardPaths::AppLocalDataLocation（%LOCALAPPDATA%\GoodyBox\GoodyBox）
    // 是全部用户数据的落点（P1-1 Paths 单一出口依赖此口径）
    QApplication::setApplicationName("GoodyBox");
    QApplication::setOrganizationName("GoodyBox");
    // 托盘常驻应用：进程唯一退出入口是托盘菜单「退出」。
    // 默认的 quitOnLastWindowClosed=true 会在「设置/关于」这类无主对话框
    // 关闭时静默结束整个进程，必须显式关闭
    QApplication::setQuitOnLastWindowClosed(false);
    // 应用窗口/任务栏图标（托盘图标由 MainWindow 单独设置）
    QApplication::setWindowIcon(QIcon(":/app_icon.svg"));

    // 统一使用 Fusion 风格：Win10 的 windowsvista 原生风格与深色调色板/QSS
    // 组合存在文字颜色不生效等非确定渲染（故障机实测：深色下源文本呈灰色），
    // Fusion 完全由 Qt/QSS 接管，跨 Windows 版本表现一致
    QApplication::setStyle(QStyleFactory::create("Fusion"));

    // 全局字体栈（2026-11-19 Fluent 改版 M0）：西文/数字 Segoe UI Variable
    // （Win11）→ Segoe UI，中文回退微软雅黑——Win10 上不再落到宋体。
    // 只改字体族，保留默认字号（9pt）；token 刻度由各窗口按需细排
    {
        QFont appFont = app.font();
        appFont.setFamilies({QStringLiteral("Segoe UI Variable Text"),
                             QStringLiteral("Segoe UI"),
                             QStringLiteral("Microsoft YaHei UI")});
        app.setFont(appFont);
    }

#ifdef Q_OS_WIN
    if (doubleLaunch) {
        QMessageBox::information(nullptr, QStringLiteral("GoodyBox"),
                                 QStringLiteral("GoodyBox 已在运行（托盘图标处）"));
        return 0;
    }
#endif

    // 主题强制覆盖（验证/演示用）：GOODYBOX_COLOR_SCHEME=light|dark；
    // 未设置时跟随系统明暗
    const QString forcedScheme = qEnvironmentVariable("GOODYBOX_COLOR_SCHEME").toLower();
    if (forcedScheme == QLatin1String("light") || forcedScheme == QLatin1String("dark"))
        QApplication::styleHints()->setColorScheme(
            forcedScheme == QLatin1String("dark") ? Qt::ColorScheme::Dark
                                                  : Qt::ColorScheme::Light);

    // --quit 事件监听（QApplication 就绪后挂；触发=托盘「退出」同链 quit）
#ifdef Q_OS_WIN
    if (quitEvent) {
        auto *quitNotifier = new QWinEventNotifier(quitEvent, &app);
        QObject::connect(quitNotifier, &QWinEventNotifier::activated, &app,
                         [quitNotifier](HANDLE) {
                             quitNotifier->setEnabled(false); // 一次性，退出即收
                             QCoreApplication::quit();
                         });
    }
#endif

    goodybox::MainWindow w;
    // MainWindow 为纯 QObject（托盘 + 热键），无需显示窗口
    const int rc = app.exec();
    // 退出可观测化（2026-12-02 静默退出事件后补）：有序退出必经此行在
    // %TEMP%/goodybox_qt.log 留痕；缺此行=非事件循环退出（原生崩溃/外部
    // 强杀），取证走 CrashReporter/WER
    qInfo("main: 事件循环退出 rc=%d", rc);
    return rc;
}
