#pragma once

#include "HotkeyButton.h"

#include <QDialog>
#include <QHash>
#include <QPair>
#include <QTimer>

class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QToolButton;


namespace goodybox {

class AppServices;
class ElasticNavIndicator;
class ToggleSwitch;

// ============================================================
// 设置对话框（Win11 Fluent 范式，2026-11-19 UI 改版 M1）：
// 左侧导航 + 右侧滚动页，页内为 SettingCard 分组卡片（图标留白版：
// 标题 + 一行描述 + 右侧即时控件），开关统一用 ToggleSwitch。
//
// 交互语义（改版后）：所有设置【即时生效】——控件变更即写 Settings/
// CalendarSettings 并经 AppServices::notifySettingsChanged 广播（原
// OK/Cancel 确认制移除；文本框走 400ms 防抖，关闭前冲刷防丢尾）。
// T-120：大模型 API 组移驻网页「智能体设置」（本页变跳转卡）；左导航带
// 弹性侧划线（ElasticNavIndicator，网页同物理口径）。
// 主题跟随系统明暗（QStyleHints::colorSchemeChanged → applyTheme 全量
// 重设，色值一律 Fluent token，见 ui/theming/FluentTheme.h）。
// ============================================================
class SettingsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SettingsDialog(AppServices *services = nullptr, QWidget *parent = nullptr);
    void openCalendarPage(); // 导航定位到「桌面日历」页

protected:
    void done(int r) override; // 关闭前冲刷文本防抖提交，保证落盘完整

private slots:
    void applyTheme(); // 主题应用（构造末尾 + 系统明暗切换时重取 token）

private:
    QWidget *buildGeneralPage();
    QWidget *buildHotkeysPage(); // 全局快捷键（T-097：录入式改键，即时重绑）
    QWidget *buildCapturePage();
    QWidget *buildTranslatePage();
    QWidget *buildMonitorPage();
    QWidget *buildSearchPage(); // 全盘秒搜（T-112 独立成页：索引/重建/快照目录）
    QWidget *buildGoodyPage();
    QWidget *buildSyncPage(); // 待办云同步（T-130：开关/服务器/登录/状态行）
    QWidget *buildBoxPage();  // 收纳盒（T-137 自通用页拆出独立成页）
    QWidget *buildCalendarPage();
    void updateAutoStartButton();
    void commitSettings();       // 表单当前值 → Settings/CalendarSettings + 广播
    void scheduleTextCommit();   // QPlainTextEdit 防抖提交入口
    void flushPendingCommit();   // 关闭前冲刷未落盘的文本变更
    void connectInstant(QWidget *w); // 按控件类型连接变更信号 → commitSettings
    QStringList parseDomains() const;                  // 逗号/顿号分隔的领域输入 → 列表
    QList<QPair<QString, QString>> parseTerms() const; // "原文=译文" 逐行 → 翻译对
    void saveHotkeySetting(const QString &name, quint32 vk, quint32 mods); // T-097 改键持久化

    AppServices *m_services = nullptr; // 即时广播/日历功能按钮（可为空，单测场景）
    QTimer m_textCommitTimer;          // 文本编辑提交防抖（400ms 单发）

    // 导航
    QListWidget *m_nav = nullptr;
    QStackedWidget *m_pages = nullptr;
    ElasticNavIndicator *m_navIndicator = nullptr; // T-120：左导航弹性侧划线

    // 通用（T-137：外观组配色方向/颜色模式也在此页）
    QPushButton *m_autoStart = nullptr; // 开机启动开关（加入/取消）
    QComboBox *m_colorModeCombo = nullptr;      // 颜色模式（跟随系统/浅色/深色）

    // 收纳盒页（T-137 独立成页）
    ToggleSwitch *m_boxVisibleSwitch = nullptr; // 收纳盒显示开关（T-069b，即时槽不走 commit）

    // 快捷键（T-097）
    QHash<QString, HotkeyButton *> m_hotkeyButtons; // 名字 → 录入按钮
    QHash<QString, QPair<quint32, quint32>> m_hotkeyBefore; // 录入前键位（失败回显）
    QLabel *m_hotkeyStatus = nullptr;               // 改键结果行（错误就地显示）

    // 翻译（T-120：API 凭据组已迁网页「智能体设置」，本页只剩注入项）
    QLineEdit *m_domainEdit = nullptr; // 翻译领域（逗号分隔）
    QPlainTextEdit *m_termsEdit = nullptr; // 专有名词翻译对（每行 "原文=译文"）

    // 截图与贴图
    QLineEdit *m_dirEdit = nullptr; // 贴图默认保存文件夹

    // 活动监控
    ToggleSwitch *m_monEnabledSwitch = nullptr;
    ToggleSwitch *m_monOcrSwitch = nullptr;
    QSpinBox *m_monIdleSpin = nullptr;
    QSpinBox *m_monRetentionSpin = nullptr;

    // 智能体页（T-108 M3 起 GAH 独立键区：开关/状态/入口/待办自动管理；
    // 模型与 key 统一跟随翻译页配置——用户决议；DSH 过渡组已随退役摘除）
    ToggleSwitch *m_gahKeepAliveSwitch = nullptr; // GAH 管家随 GoodyBox 常驻（gah/keepAlive，自有持久化不经 commit）
    ToggleSwitch *m_agentTodoSwitch = nullptr;  // 待办自动管理（agent/todoAutoManage，每小时任务开关）

    // 同步页（T-130/T-132；自有持久化不经 commit，改动即写 ini 并广播）
    ToggleSwitch *m_syncEnabledSwitch = nullptr; // 同步总开关（sync/enabled）
    QLineEdit *m_syncServerEdit = nullptr;       // 服务器地址
    QLineEdit *m_syncCaEdit = nullptr;           // 自建 CA 证书路径（TLS 钉扎）
    QLabel *m_syncAccountLabel = nullptr;        // 登录态（已登录：<user> / 未登录）
    QLabel *m_syncStatusLabel = nullptr;         // 同步状态行（1s 轮询）

    // 桌面日历（CalendarSettings JSON 存储；T-056 起日历面版只留翻页+调整）
    ToggleSwitch *m_calDutySwitch = nullptr;    // 桌面日历总开关（T-069b，即时槽不走 commit）
    ToggleSwitch *m_calLunarSwitch = nullptr;   // 显示农历 / 节气 / 节日
    ToggleSwitch *m_calWeekNumSwitch = nullptr; // 显示周数
    ToggleSwitch *m_calEventsSwitch = nullptr;  // 显示日程内容
    ToggleSwitch *m_calGuideSwitch = nullptr;   // 显示首次使用提示
    ToggleSwitch *m_calListSwitch = nullptr;    // 显示日历清单（=hidden 取反）
    QSpinBox *m_calFontSpin = nullptr;          // 字号 70-160%
    QSpinBox *m_calRemindSpin = nullptr;        // 代办提醒全局默认提前量（分钟，0=不提醒）
    QComboBox *m_calThemeCombo = nullptr;       // 配色方向（T-136 四方向制；T-137 迁通用外观组）
    QSlider *m_calOpacitySlider = nullptr;      // 底板不透明度 20-100%（T-103 外观）
    QLabel *m_calOpacityLabel = nullptr;        // 透明度当前值标签
};

} // namespace goodybox
