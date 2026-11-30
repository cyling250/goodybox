#pragma once

#include <QDate>
#include <QHash>
#include <QRect>
#include <QSize>
#include <QString>
#include <QWidget>
#include <functional>

class QKeyEvent;
class QMouseEvent;
class QLineEdit;
class QTimeEdit;
class QToolButton;
class QWheelEvent;

namespace poptools {

class CalendarTaskStore;
struct CalendarTaskItem;

// 摘要以 txt 弹出（系统 notepad，用户指定形态）：md 原文写 %TEMP% 副本后
// startDetached（副本归 notepad 所有，GoodyBox 不清理）。2026-11-22 从
// CalendarPanel 提升为域内共享自由函数：月报链接（面板）与日报链接（代办
// 面板标题行）共用。
void openDigestInNotepad(const QString &path);

// ============================================================
// 当日代办面板（T-088，2026-11-30 用户需求：双击日历显示出来的应该是代办）：
// 由原纯文本日程编辑器（CalendarEventEditor）重做为代办列表——每行
// 复选框完成 / 文本划线 / 时间与提醒标记 / 删除；行右键或点击提醒标记
// 改提前量。底部输入行（T-090 拆分）：文本框（可拖入文本/文件）+
// 全天/定时切换 + 只选时分的定时器，回车新增。数据沿用
// CalendarTaskStore（Text/Done/Time 兼容旧档，id/Remind/Notified 新字段）。
// 每次操作即时经 applyDelta 落盘（不再有缓冲整写回），关窗即纯关闭。
// 无边框深色窗：ESC / Ctrl+S / 失焦 / 外点（宿主钩子）→ requestClose。
// ============================================================
class CalendarTodoPanel : public QWidget
{
    Q_OBJECT
public:
    // 逻辑尺寸（面板按 dpr 折算定位钳制，同原编辑器 S-07 约定）
    static constexpr QSize kPanelSize{380, 420};

    // digestPath：当日 Goody 日报 md 路径（空 = 无日报，不画链接）
    // onChanged：任一条目变更后回调（宿主用于重绘桌面格子）；可空
    CalendarTodoPanel(const QDate &date, CalendarTaskStore *store, const QPoint &pos,
                      const QString &digestPath = QString(),
                      std::function<void()> onChanged = {}, QWidget *parent = nullptr);

    // 关窗（公开：宿主的全局鼠标钩子兜底"点外即关"调用）。所有操作已即时
    // 落盘，此处只 close，无保存语义；右键菜单在开时忽略（钩子把菜单项
    // 点击也判为"点外"）
    void requestClose();

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    // WindowDeactivate 失焦即关（m_menuOpen 防右键菜单误关）
    bool event(QEvent *event) override;

private:
    // 单条目增量写入：每次都从 store 现读当日列表 → 变更 → set 落盘（缩小
    // 与 MCP 并发写的互踩窗口），再同步本地视图/重绘/通知宿主
    void mutateItems(const std::function<void(QVector<CalendarTaskItem> &)> &fn);
    void addFromInput();
    // 「全天/定时」切换：定时模式启用时分选择器并预填整点
    void setTimedMode(bool timed);
    void toggleDone(int row);
    void removeRow(int row);
    void setRowRemind(int row, int remindMinutes); // 变更即复位 notified
    // 提前量子菜单（右键行 / 点击行内提醒标记共用；m_menuOpen 护栏）
    void showRemindMenu(int row, const QPoint &globalPos);
    // ---- 变高行几何（T-091：条目自动换行，行高随行数增长）----
    int textWrapWidth() const;   // 文本换行区宽（预留右侧胶囊/× 列）
    int wrapLines(int row) const; // 第 row 条文本换行后的行数（无上限，滚动承接）
    int rowHeight(int row) const; // 行高 = max(单行基准, 行数×行高 + 上下留白)
    void rebuildRows();           // m_rowTops 前缀和重建（mutateItems 后必调）
    int contentH() const;         // 全部行总高（滚动上限）
    int rowAt(const QPoint &pos) const; // 列表区 y → 行下标（含滚动偏移）；未命中 -1
    QRect rowRect(int row) const;       // 行下标 → 视口矩形（滚动后，变高）
    QRect scrollThumbRect() const;      // 滚动条滑块矩形（内容不超视口时无效）
    void clampScroll();

    QDate m_date;
    CalendarTaskStore *m_store = nullptr;
    QString m_digestPath; // 当日日报 md 路径（空 = 不画链接）
    std::function<void()> m_onChanged;

    QLineEdit *m_input = nullptr;        // 待办文本（可拖入文本/文件，T-090）
    QToolButton *m_allDayBtn = nullptr;  // 全天/定时 切换（按下=全天默认态）
    QTimeEdit *m_timeEdit = nullptr;     // 定时模式的时分选择器（只选小时分钟）
    QVector<CalendarTaskItem> m_items; // 视图副本（写入权威在 store，见 mutateItems）
    QVector<int> m_rowTops;            // 行顶前缀和（content 坐标；T-091 变高行）
    QHash<int, QRect> m_remindChips;   // 行下标 → 提醒胶囊矩形（paintEvent 记表，命中查询用）
    int m_scrollY = 0;
    bool m_scrollDrag = false; // 滚动条滑块拖拽中（T-091）
    int m_scrollDragOff = 0;   // 按点相对滑块顶的偏移
    bool m_closing = false;
    bool m_menuOpen = false;

    // 命中矩形（paintEvent 每帧算好，mousePress 直接查表；滚动后随行矩形走）
    QRect m_digestRect;
    QRect m_closeRect;
    int m_listTop = 0;
    int m_listHeight = 0;
};

} // namespace poptools
