#pragma once

#include <QElapsedTimer>
#include <QMenu>
#include <QPointer>
#include <QObject>
#include <QSystemTrayIcon>
#include <QTimer>

#include "FeatureRegistry.h"
#include "ui/settings/SettingsDialog.h"
#include "core/hotkey/GlobalHotKey.h"

namespace goodybox {

class TodoProposalDialog;
class AppServices;
class DesktopSurfaceHost;
class CaptureHistoryJob;
class RapidOcrService;

// ============================================================
// 应用外壳（组合根）：系统托盘 + 共享服务装配 + 功能模块注册。
//
// 各功能（截图 / 贴图 / 划词翻译）以 IFeatureModule 实现
// （modules/），本类不承载具体功能逻辑；拔插功能 = 增删下方一处模块注册。
// 职责：
//   * 组装共享服务（热键注册器 / OCR 引擎 / 托盘菜单）到 AppServices
//   * 注册并装配全部功能模块（FeatureRegistry）
//   * 外壳自有托盘项（设置 / 关于 / 退出）
// ============================================================
class MainWindow : public QObject
{
    Q_OBJECT
public:
    explicit MainWindow(QObject *parent = nullptr);
    ~MainWindow() override; // shutdownAll：模块撤销能力槽，先于成员逆序析构

private slots:
    void onShowSettings(bool openCalendarPage = false);


private:
    QPointer<SettingsDialog> m_settingsDlg; // T-119：非模态设置（应用级窗口互不遮挡）
    bool m_authLostPromptShown = false; // 401 失效弹窗防重入（exec 嵌套事件循环
                                        // 期间再触发槽直接返回，防叠弹，批 A2）
    // 更新自查：interactive=false 为启动静默检查（仅发现新版时提示），
    // true 为关于对话框手动检查（无更新/失败也反馈）
    void doUpdateCheck(bool interactive);

    QSystemTrayIcon *m_tray;
    QMenu *m_menu;
    QTimer *m_updateTimer = nullptr;    // 24h 定期更新自查（T-077）
    int m_agentDeadCount = -1;          // agent 死信角标当前值（-1=未初始化，防重复合成）
    GlobalHotKey m_hotKey;              // 全局热键注册器（nativeEventFilter 由该类安装）
    RapidOcrService *m_ocr = nullptr;  // 共享 OCR 引擎（子进程昂贵，全局唯一）
    CaptureHistoryJob *m_captureHistory = nullptr; // 截图历史标注+清理（T-074）
    DesktopSurfaceHost *m_desktopSurface = nullptr; // 桌面表面（贴壁纸面板共用注入通道）
    AppServices *m_services = nullptr;  // 共享服务与贡献点
    QTimer *m_todoProposalDebounce = nullptr;      // T-122：提案弹窗 5s 防抖
    TodoProposalDialog *m_todoProposalDialog = nullptr; // 裁决弹窗常驻单例
    QElapsedTimer m_todoProposalCooldown;          // 关闭后 10 分钟冷却
    // 冷却到期补弹（批4）：关闭后 10min 触发一次，仍有未裁决提案则经
    // debounce 既有路径补弹（期内新提案只刷新 debounce、到期无再现触发）
    QTimer *m_todoProposalCooldownTimer = nullptr;
    FeatureRegistry m_registry;         // 功能模块注册表
};

} // namespace goodybox
