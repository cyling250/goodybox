#pragma once

#include "core/update/DshDesktopSetupService.h"

#include <QElapsedTimer>
#include <QWidget>

class QLabel;
class QProgressBar;
class QPushButton;

namespace goodybox {

// ============================================================
// DshSetupWizard（T-083）：DeepSeek Harness 桌面端安装向导。
//
// 进程内单例（ensureShown，非模态不阻塞）：未安装桌面端时由
// DshModule::openChat 拉起，接管 DshDesktopSetupService 全流程——
// 查源 → 下载（进度/速度/剩余时间，可取消留断点）→ 校验 → 静默安装 →
// 自动启动，全程免确认；失败给「重试」「手动安装」出口（手动 = 已缓存
// 安装包则调出可见安装界面，否则浏览器直开官方下载位）。
// Fluent token 主题（CalendarSearchForm 同款：跟随系统明暗切换）。
// ============================================================
class DshSetupWizard : public QWidget
{
    Q_OBJECT
public:
    // 唤起入口：无实例则创建并启动流程；已有实例前置并按状态续跑/重试
    static void ensureShown(const QString &targetExe);

private:
    explicit DshSetupWizard(QWidget *parent = nullptr);
    void applyTheme();
    void applyPhase(DshDesktopSetupService::Phase phase, const QString &detail);
    void setButtons(bool cancel, bool retry, bool manual, bool close);
    QString progressDetail(qint64 received, qint64 total) const;

    DshDesktopSetupService *m_service = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_detail = nullptr;
    QProgressBar *m_bar = nullptr;
    QPushButton *m_cancelBtn = nullptr;
    QPushButton *m_retryBtn = nullptr;
    QPushButton *m_manualBtn = nullptr;
    QPushButton *m_closeBtn = nullptr;
    mutable QElapsedTimer m_speedClock; // 下载速率差分（逐进度信号采样；
    mutable qint64 m_speedLastBytes = 0; // progressDetail 为 const，采样态可变）
    QString m_targetExe;
};

} // namespace goodybox
