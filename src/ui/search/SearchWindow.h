#pragma once

#include <QSize>
#include <QWidget>
#include <QVector>

#include "core/search/FileIndex.h"

class QLabel;
class QLineEdit;
class QListWidget;
class QTimer;

namespace goodybox {

class SearchEngine;

// ============================================================
// SearchWindow：Spotlight 式全局文件搜索迷你框（T-093 用户拍板形态）。
// 无边框置顶深色窗（CalendarTodoPanel 配方）；上输入 / 中结果 / 底状态行。
// 交互：边输边搜（120ms 防抖）；↑↓ 选择；回车打开文件；
// Shift/Ctrl+Enter 在资源管理器中定位；Esc 隐藏；失焦即隐藏（Spotlight 惯例）。
// Alt+Q 全局唤起/隐藏由 SearchModule 注册；引擎状态（索引进度/就绪数）
// 经 statusChanged 刷进底部状态行。
// ============================================================
class SearchWindow : public QWidget
{
    Q_OBJECT
public:
    static constexpr QSize kWindowSize{640, 430};

    explicit SearchWindow(SearchEngine *engine, QWidget *parent = nullptr);

    // 唤起/隐藏（模块热键与托盘入口共用）：光标所在屏上部居中，防副屏
    void togglePopup();

protected:
    void showEvent(QShowEvent *event) override;    // 开窗淡入（motion::windowIn）
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;            // WindowDeactivate 失焦隐藏
    bool eventFilter(QObject *obj, QEvent *event) override; // 输入框键盘接管

private:
    void submitSearch();
    void refreshStatus();
    void activateSelected(bool revealFolder);

    SearchEngine *m_engine = nullptr;
    QLineEdit *m_input = nullptr;
    QListWidget *m_list = nullptr;
    QLabel *m_status = nullptr;
    QTimer *m_debounce = nullptr;
    QVector<FileSearchResult> m_results;
    quint64 m_jobId = 0;          // 在飞任务 id（结果对账）
    QString m_engineStatus;       // 引擎状态行（索引进度/就绪数）
    QString m_resultStats;        // 最近一次查询统计（命中数/耗时）
};

} // namespace goodybox
