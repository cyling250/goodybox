#pragma once

#include <QDate>
#include <QHash>
#include <QPair>
#include <QRect>
#include <QSet>
#include <QSize>
#include <QString>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <functional>

class QKeyEvent;
class QMouseEvent;
class QLineEdit;
class QPlainTextEdit;
class QTimeEdit;
class QToolButton;
class QVariantAnimation;
class QWheelEvent;

namespace goodybox {

class CalendarTaskStore;
struct CalendarTaskItem;

// 摘要以 txt 弹出（系统 notepad，用户指定形态）：md 原文写 %TEMP% 副本后
// startDetached（副本归 notepad 所有，GoodyBox 不清理）。2026-11-22 从
// CalendarPanel 提升为域内共享自由函数：月报链接（面板）与日报链接（代办
// 面板标题行）共用。
void openDigestInNotepad(const QString &path);

// ============================================================
// 当日代办面板（T-088 双击弹出；T-095 卡片化重绘；T-100 编辑下沉输入区）：
// 每条代办一张圆角卡片——左缘 :: 拖拽把手 + 复选框 + 标题行（时间/提醒胶囊、
// ✏ 编辑钮与 ×）。卡片只读不原地编辑（T-100 用户指示：编辑统一下沉到输入
// 区，点 ✏ 回填标题/简介/时间 → 输入区改 → 回车保存替换原条目，Esc 取消）。
// 底部输入区两行：第一行 = 标题（≤10 字硬限）+ 全天/定时 + 时分；第二行 =
// 简介固定 4 行滚动块；标题行/简介行回车都是确认、Shift+Enter 换行（简介）。
// 三效果参数照搬 donglang.linter.top 文档
// （requirements/20261201-todo-cards-effects.md）：
// - accordion：点标题 300ms ease-in-out 平滑展开/收起——先量收起/展开两个
//   实测高度再插值，收起等高度收完才真摘展开键；动画中再点从当前高度掉头
// - drag-reorder：把手拖拽——拖动只位移让位（200ms cubic-bezier(0.2,0,0,1)，
//   不改数据），落手 reorderRows 一次性重排并同帧清位移；抬起放大 1.04；
//   键盘 ↑↓/空格 等价操作
// - swipe-dismiss：卡体横滑跟手（无过渡）+ 透明度随滑比例降（满一项宽降
//   0.4、共降最多 0.6）；松手过 40% 项宽或快甩（≥0.5px/ms 且 ≥40px）→
//   飞出（项宽+40px、透明度 0）→ 高度收 0 → 才删数据；不过线弹回。点 ×
//   同款飞出动画。卡片间距写行自身外距（收高删项后项不跳）
// 减少动态（Win32 SPI_GETCLIENTAREAANIMATION）→ 全部直达终态、功能不阉割。
// 读屏提示经 QAccessible 事件尽力而为。动画只改绘制不改数据（脚本失效内
// 容仍可见的 Qt 同构：动画中断/异常不影响数据与可见性）。
// 数据沿用 CalendarTaskStore（text/done/time 兼容旧档；title/description
// 卡片双字段 T-095，title 空回退 text 展示）。每次操作即时经 applyDelta
// 落盘，关窗即纯关闭。无边框深色窗：ESC / Ctrl+S / 失焦 / 外点 → 关窗。
// ============================================================
class CalendarTodoPanel : public QWidget
{
    Q_OBJECT
public:
    // 逻辑尺寸（面板按 dpr 折算定位钳制，同原编辑器 S-07 约定）；T-100 输入
    // 区两行（标题+4 行简介）较单行加高 ~98px，面板随之拔高
    static constexpr QSize kPanelSize{380, 520};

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
    // ---- 展示口径 ----
    QString itemKey(int row) const;  // 展开态/动画键：id 优先，旧档空 id 回退 text
    QString displayTitle(int row) const;

    // 单条目增量写入：每次都从 store 现读当日列表 → 变更 → set 落盘（缩小
    // 与 MCP 并发写的互踩窗口），再同步本地视图/重绘/通知宿主
    void mutateItems(const std::function<void(QVector<CalendarTaskItem> &)> &fn);
    // 底部输入区唯一确认口（标题行/简介行回车共用）：编辑态=替换原条目
    //（T-100），新增态=追加
    void confirmInput();
    // 「全天/定时」切换：定时模式启用时分选择器并预填整点
    void setTimedMode(bool timed);
    // 程序化设置时间控件（回填条目用；不发 toggled、不预填当前时刻）
    void setTimeFields(const QString &time);
    void toggleDone(int row);
    void removeRow(int row);
    void setRowRemind(int row, int remindMinutes); // 变更即复位 notified
    void reorderRows(int from, int to); // 拖拽落手一次性重排（顺序落盘）
    // 提前量子菜单（右键行调用；m_menuOpen 护栏）
    void showRemindMenu(int row, const QPoint &globalPos);
    // 底部输入区提醒钮（T-101：提醒设置下沉输入区；选项与右键菜单同源，
    // 应用到输入区挂的条目——编辑态随回车落盘，新增态作下一条的提前量）
    void showInputRemindMenu();
    void setInputRemind(int minutes);

    // ---- 卡片几何（行 = 卡片 + 上下外距；动画中的行高走插值表） ----
    int cardHeight(int row) const;        // 当前高（accordion 动画中取插值）
    int settledCardHeight(int row) const; // 终态高（收起/展开由 m_expandedKeys）
    int descHeight(int row) const;        // 简介换行实测高（展开附加量）
    int descLines(int row, int *lineH = nullptr) const;
    int rowHeight(int row) const;         // cardHeight + 上下外距（间距写行自身）
    void rebuildRows();                   // m_rowTops 前缀和重建（几何变更必调）
    int contentH() const;
    int rowAt(const QPoint &pos) const;   // 视口 y → 行下标（几何位，不含位移）；-1
    QRect rowRect(int row) const;         // 行矩形（含外距，视口系）
    QRect cardRect(int row) const;        // 卡片矩形（行内收外距）
    int rowShift(int row) const;          // 拖拽让位当前位移（动画插值，视口 y 向）
    QRect scrollThumbRect() const;
    void clampScroll();

    // ---- accordion（300ms ease-in-out；收起播完才摘展开键） ----
    void toggleExpand(int row);
    bool isExpanded(int row) const;
    void startAccAnim(int row, int fromH, int toH, bool expanding);
    QSet<QString> m_expandedKeys;          // 展开态键（itemKey 口径）
    QHash<int, qreal> m_accHeights;        // 动画中的卡片高（插值当前值）
    QHash<int, QVariantAnimation *> m_accAnims;

    // ---- drag-reorder（拖动只位移；落手才重排+清位移，同帧） ----
    void beginDrag(int row, int grabDy, bool keyboard);
    void updateDrag(const QPoint &pos);    // 鼠标拖拽：跟手 + 让位重算
    void startShiftAnim(int row, qreal to); // 让位动画（200ms bezier；含目标表）
    void applyShiftTargets();              // 依 target 重算各行让位目标并动画
    int dropIndexFor(int draggedRow) const; // 拖拽中点 → 落点预测
    void keyboardMove(int steps);          // 键盘拿起态 ↑↓ 换位
    void finishDrag(bool commit);          // commit=落手重排；false=取消归位
    void clearShifts();                    // 杀让位动画+清表
    struct DragState {
        bool active = false;
        int row = -1;
        int grabDy = 0;        // 按点相对行顶偏移（鼠标态）
        qreal dragY = 0;       // 拖起卡片顶（content 坐标）
        int target = -1;       // 落点预测（重排后下标）
        bool keyboard = false; // 键盘拿起（dragY 停原位，↑↓ 换 target）
    };
    DragState m_drag;
    QHash<int, qreal> m_rowShift;                      // 让位当前值
    QHash<int, qreal> m_rowShiftTarget;                // 让位目标值（变更才重启动画）
    QHash<int, QVariantAnimation *> m_shiftAnims;
    QVariantAnimation *m_liftAnim = nullptr;
    qreal m_lift = 1.0;                                // 抬起缩放 1.0→1.04

    // ---- swipe-dismiss（跟手无过渡；松手飞出/弹回；× 同款） ----
    void beginSwipe(int row, const QPoint &pos);
    void updateSwipe(const QPoint &pos);               // 意图判定 + 跟手
    void settleSwipe();                                // 松手阈值判定
    void startDismiss(int row, qreal fromDx);          // 飞出→收高→删（× 同款）
    void startFlyBack();                               // 未过线弹回
    int swipeDismissRow() const;                       // 锁定绘制中的行（dismiss/滑走）
    qreal swipeAlphaOf(qreal dx, qreal cardW) const;   // 滑比例 → 透明度（满宽降 0.4）
    struct SwipeState {
        int row = -1;
        qreal startX = 0, startY = 0;
        qreal dx = 0;
        bool pending = false;  // 已按下未判定
        bool decided = false;  // 判定横滑（>6px 且 |dx|>|dy|）
        bool abandoned = false;// 判定竖向意图（放弃横滑，交还点击/滚动）
        qint64 lastMs = 0;     // 甩速采样（近 80ms 窗）
        qreal lastX = 0;
        qreal velocity = 0;    // px/ms（正 = 向右）
    };
    SwipeState m_swipe;
    QVariantAnimation *m_swipeAnim = nullptr;
    int m_dismissRow = -1;   // 飞出/收高动画中的行（绘制专用，命中跳过）
    qreal m_flyDx = 0;
    qreal m_flyAlpha = 1.0;
    qreal m_collapseK = 1.0; // 收高系数 1→0（含外距一起收，删后无跳）
    bool m_flying = false;   // true=飞出中 false=弹回中

    // ---- 编辑模式（T-100：卡片只留 ✏ 按钮，编辑统一下沉到输入区——
    // 点击回填标题/简介/时间，回车保存替换原条目，Esc 取消） ----
    void beginEdit(int row);
    void cancelEdit();
    int m_editingRow = -1; // 编辑中的行下标；-1 = 非编辑态（输入区=新增）

    // ---- 键盘与读屏 ----
    void announce(const QString &msg); // QAccessible 尽力而为
    int m_cursorRow = -1;              // ↑↓ 键选择行（焦点环绘制）

    // ---- 减少动态 ----
    bool reducedMotion() const;

    QDate m_date;
    CalendarTaskStore *m_store = nullptr;
    QString m_digestPath; // 当日日报 md 路径（空 = 不画链接）
    std::function<void()> m_onChanged;

    QLineEdit *m_input = nullptr;        // 标题输入（≤10 字硬限，可拖入文本/文件，T-090/100）
    QPlainTextEdit *m_descInput = nullptr; // 简介输入：固定 4 行滚动块（T-100 输入区第二行）
    QToolButton *m_allDayBtn = nullptr;  // 全天/定时 切换（按下=全天默认态）
    QTimeEdit *m_timeEdit = nullptr;     // 定时模式的时分选择器（只选小时分钟）
    QToolButton *m_remindBtn = nullptr;  // 提醒钮：显示当前提前量，点开选项菜单（T-101）
    int m_inputRemind = -1;              // 输入区挂的提前量（-1=跟随全局；回车随确认落盘）
    bool m_titleHintActive = false;   // 空标题提示进行中（可重入保护）
    QTimer m_titleHintTimer;          // 单飞 2s：到期还原干净占位（构造里接信号）
    QString m_titleHintPh;            // 干净基线（首次触发时捕获）
    QString m_titleHintCss;
    QVector<CalendarTaskItem> m_items; // 视图副本（写入权威在 store，见 mutateItems）
    QVector<int> m_rowTops;            // 行顶前缀和（content 坐标；变高行）
    QHash<int, QRect> m_xRects;        // 行下标 → × 命中矩形（paintEvent 记表）
    QHash<int, QRect> m_editRects;     // 行下标 → ✏ 命中矩形（paintEvent 记表）
    // 简介排版缓存（descLines 用）：键=描述+换行宽，值=行数+行高。失效口径：
    // 面板宽固定 kPanelSize 且无 resizeEvent（宽度不变缓存恒有效），唯一失效
    // 点 = mutateItems（数据变更唯一写路径）末尾清空
    mutable QHash<QString, QPair<int, int>> m_descMeasure;
    QHash<QString, int> m_descScroll; // 展开简介区块内滚动偏移（T-117：按条目键）
    int m_scrollY = 0;
    bool m_scrollDrag = false; // 滚动条滑块拖拽中（T-091）
    int m_scrollDragOff = 0;   // 按点相对滑块顶的偏移
    bool m_closing = false;
    bool m_menuOpen = false;

    // 点击意图仲裁（按点；松手未判定横滑 = 点击）
    QPoint m_pressPos;

    // 命中矩形（paintEvent 每帧算好，mousePress 直接查表；滚动后随行矩形走）
    QRect m_digestRect;
    QRect m_closeRect;
    int m_listTop = 0;
    int m_listHeight = 0;
};

} // namespace goodybox
