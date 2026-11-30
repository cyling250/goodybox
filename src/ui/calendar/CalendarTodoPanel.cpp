#include "CalendarTodoPanel.h"

#include "CalendarPaintUtils.h" // 圆角矩形路径（S-03 模块内收敛）
#include "core/calendar/CalendarTaskStore.h"
#include "core/calendar/ChineseCalendar.h"
#include "core/calendar/TodoScheduler.h" // kMaxLeadMinutes（提醒子菜单上限）
#include "ui/ThemeColors.h" // overlay::warmAccent（T-071 橙收敛）
#include "ui/theming/FluentTheme.h"

#include <QAction>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QProcess>
#include <QStandardPaths>
#include <QTimeEdit>
#include <QToolButton>
#include <QUrl>
#include <QWheelEvent>

namespace poptools {

namespace {
// 行高与列表几何（本文件绘制与命中共用一套常量，禁散写字面量）
constexpr int kTitleH = 44;
constexpr int kInputH = 46;
constexpr int kRowH = 33;
constexpr int kChipH = 18;  // 时间/提醒小胶囊高
constexpr int kXBtnW = 20;  // 行尾 × 命中区宽
constexpr int kAllDayBtnW = 56; // 全天/定时切换钮宽（T-090）
constexpr int kTimeEditW = 84;  // 时分选择器宽（T-090）
constexpr int kTextRightReserve = 180; // 文本换行区右预留（时间+提醒胶囊+×+边距，T-091）
constexpr int kScrollW = 6;            // 滚动条宽（T-091）

// 行基准字体（绘制与换行测量共用一份，T-091 变高行几何依赖它）
QFont panelRowFont()
{
    QFont f;
    f.setFamilies({ QStringLiteral("SimSun"), QStringLiteral("Microsoft YaHei UI") });
    f.setPixelSize(14);
    return f;
}

// 待办文本输入框：支持把选中文本/文件拖进来直接作为代办内容（T-090 用户
// 需求"支持拖动的文本框"）。QLineEdit 原生只接文本拖放且行为随平台浮动，
// 显式接管：文本 → 整体替换（拖入=新代办语义），文件 → 取文件名（去扩展名
// 前不动，空白分隔多文件）
class DropLineEdit : public QLineEdit
{
public:
    using QLineEdit::QLineEdit;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData()->hasText() || event->mimeData()->hasUrls())
            event->acceptProposedAction();
    }
    void dragMoveEvent(QDragMoveEvent *event) override
    {
        if (event->mimeData()->hasText() || event->mimeData()->hasUrls())
            event->acceptProposedAction();
    }
    void dropEvent(QDropEvent *event) override
    {
        QString text;
        if (event->mimeData()->hasUrls()) {
            QStringList names;
            const QList<QUrl> urls = event->mimeData()->urls();
            for (const QUrl &u : urls)
                names << (u.isLocalFile() ? QFileInfo(u.toLocalFile()).fileName()
                                          : u.toString());
            text = names.join(QLatin1Char(' '));
        } else if (event->mimeData()->hasText()) {
            text = event->mimeData()->text().simplified();
        }
        if (!text.isEmpty()) {
            setText(text);
            setFocus();
        }
        event->acceptProposedAction();
    }
};
} // namespace

void openDigestInNotepad(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return;
    const QString base = QFileInfo(path).completeBaseName(); // 2026-11-18 / 2026-11
    const QString txt = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                        + QStringLiteral("/GoodyBox工作摘要_") + base
                        + QStringLiteral(".txt");
    QFile out(txt);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    out.write(f.readAll());
    out.close();
    QProcess::startDetached(QStringLiteral("notepad.exe"), {txt});
}

CalendarTodoPanel::CalendarTodoPanel(const QDate &date, CalendarTaskStore *store,
                                     const QPoint &pos, const QString &digestPath,
                                     std::function<void()> onChanged, QWidget *parent)
    : QWidget(parent, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
    , m_date(date)
    , m_store(store)
    , m_digestPath(digestPath)
    , m_onChanged(std::move(onChanged))
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowFlag(Qt::Tool, false);
    resize(kPanelSize); // 与面板定位共用同一常量（S-07）
    move(pos);

    m_items = store->get(date);
    clampScroll();

    // 底部输入行（T-090 拆分）：文本框（可拖入文本/文件）｜ 全天/定时 ｜
    // 时分选择器。Enter 新增；空输入 Enter = 关窗（快速收尾路径）
    const FluentTokens t = fluentTheme(true);
    const QString darkQss = QStringLiteral(
        "background: %1; color: %2; border: none; font: 13px 'SimSun'; "
        "selection-background-color: %3;")
        .arg(t.bgSubtle, t.textPrimary, t.accent);
    m_input = new DropLineEdit(this);
    m_input->setObjectName("calendarTodoInput");
    m_input->setFrame(false);
    m_input->setAcceptDrops(true);
    m_input->setPlaceholderText(
        QStringLiteral("要做什么？（可拖入文本/文件，回车添加）"));
    m_input->setStyleSheet(
        QStringLiteral("QLineEdit#calendarTodoInput { %1 padding: 8px 12px; }").arg(darkQss));

    m_allDayBtn = new QToolButton(this);
    m_allDayBtn->setCheckable(true);
    m_allDayBtn->setChecked(true); // 默认全天
    m_allDayBtn->setText(QStringLiteral("全天"));
    m_allDayBtn->setToolTip(QStringLiteral("点一下切换成「定时」，可选小时和分钟"));
    m_allDayBtn->setStyleSheet(
        QStringLiteral("QToolButton { %1 border: 1px solid rgba(255,255,255,40);"
                       " border-radius: 4px; padding: 4px 8px; }"
                       " QToolButton:checked { color: %4; }")
            .arg(darkQss, t.textPrimary, t.accent, overlay::warmAccent().name()));

    m_timeEdit = new QTimeEdit(this);
    m_timeEdit->setDisplayFormat(QStringLiteral("HH:mm")); // 只选小时和分钟（T-090）
    m_timeEdit->setAccelerated(true);
    m_timeEdit->setEnabled(false); // 全天态禁用
    m_timeEdit->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_timeEdit->setStyleSheet(
        QStringLiteral("QTimeEdit { %1 border: 1px solid rgba(255,255,255,40);"
                       " border-radius: 4px; padding: 4px 6px; }"
                       " QTimeEdit:disabled { color: rgba(160,160,160,160); }")
            .arg(darkQss));

    const int rowTop = height() - kInputH + 6;
    const int rowH = kInputH - 14;
    const int clusterW = kAllDayBtnW + 6 + kTimeEditW;
    m_input->setGeometry(8, rowTop, width() - 16 - clusterW - 6, rowH);
    m_timeEdit->setGeometry(width() - 8 - kTimeEditW, rowTop, kTimeEditW, rowH);
    m_allDayBtn->setGeometry(width() - 8 - kTimeEditW - 6 - kAllDayBtnW, rowTop,
                             kAllDayBtnW, rowH);
    connect(m_allDayBtn, &QToolButton::toggled, this,
            [this](bool allDay) { setTimedMode(!allDay); });
    connect(m_input, &QLineEdit::returnPressed, this, &CalendarTodoPanel::addFromInput);
}

// 「全天/定时」切换（T-090）：定时模式启用时分选择器并预填当前整点
void CalendarTodoPanel::setTimedMode(bool timed)
{
    m_allDayBtn->setText(timed ? QStringLiteral("定时") : QStringLiteral("全天"));
    m_timeEdit->setEnabled(timed);
    if (timed) {
        const QTime now = QTime::currentTime();
        m_timeEdit->setTime(QTime(now.hour(), now.minute())); // 预填当前时分
        m_timeEdit->setFocus();
    }
}

void CalendarTodoPanel::requestClose()
{
    // 菜单在开时一律忽略关闭请求（外点钩子把菜单项点击也判为"点外"；关窗
    // 等菜单收起后用户下一次意图）。所有变更即时落盘（mutateItems），关窗
    // 无保存语义
    if (m_closing || m_menuOpen)
        return;
    m_closing = true;
    close();
}

// ---- 数据变更（唯一写路径） ----

void CalendarTodoPanel::mutateItems(const std::function<void(QVector<CalendarTaskItem> &)> &fn)
{
    if (!m_store)
        return;
    // 从 store 现读再改：把与 MCP 并发写的互踩窗口压到单条目一读一写
    QVector<CalendarTaskItem> items = m_store->get(m_date);
    fn(items);
    // 新条目统一补 id（旧档条目在此类触碰时懒派发，AGENT 定点操作的前提）
    for (CalendarTaskItem &it : items)
        if (it.id.isEmpty())
            it.id = CalendarTaskItem::makeId();
    m_store->set(m_date, items); // 空表 = 删键 + 落盘（store 内部语义）
    m_items = items;
    clampScroll();
    m_remindChips.clear(); // 胶囊命中表随重绘重建
    update();              // 只重绘本窗（无边框小窗自绘，不涉桌面画布）
    if (m_onChanged)
        m_onChanged(); // 宿主重绘桌面格子（done 划线态）
}

void CalendarTodoPanel::addFromInput()
{
    // 时间来自右侧定时器（T-090）：全天态 = 无时间；定时态 = 选择器 HH:mm
    const QString s = m_input->text().trimmed();
    if (s.isEmpty()) {
        requestClose(); // 空行回车 = 快速关闭
        return;
    }
    const QString time = m_timeEdit->isEnabled()
                             ? m_timeEdit->time().toString(QStringLiteral("HH:mm"))
                             : QString();
    mutateItems([&s, &time](QVector<CalendarTaskItem> &items) {
        CalendarTaskItem item;
        item.text = s;
        item.time = time;
        items.append(item);
    });
    m_input->clear();
    m_input->setFocus();
}

void CalendarTodoPanel::toggleDone(int row)
{
    if (row < 0 || row >= m_items.size())
        return;
    mutateItems([row](QVector<CalendarTaskItem> &items) {
        items[row].done = !items[row].done; // 取消完成不重置 notified（防过期补弹）
    });
}

void CalendarTodoPanel::removeRow(int row)
{
    if (row < 0 || row >= m_items.size())
        return;
    mutateItems([row](QVector<CalendarTaskItem> &items) { items.removeAt(row); });
}

void CalendarTodoPanel::setRowRemind(int row, int remindMinutes)
{
    if (row < 0 || row >= m_items.size())
        return;
    mutateItems([row, remindMinutes](QVector<CalendarTaskItem> &items) {
        items[row].remindMinutes = remindMinutes;
        items[row].notified = false; // 提醒参数变了，允许按新参数再提醒
    });
}

void CalendarTodoPanel::showRemindMenu(int row, const QPoint &globalPos)
{
    if (row < 0 || row >= m_items.size())
        return;
    m_menuOpen = true;
    QMenu menu(this);
    const int cur = m_items.at(row).remindMinutes;
    const auto addLead = [&](const QString &label, int value) {
        QAction *a = menu.addAction(label);
        a->setCheckable(true);
        a->setChecked(cur == value);
        connect(a, &QAction::triggered, this, [this, row, value] { setRowRemind(row, value); });
    };
    QMenu *sub = menu.addMenu(QStringLiteral("提前提醒"));
    addLead(QStringLiteral("跟随全局默认"), -1);
    addLead(QStringLiteral("不提醒"), 0);
    sub->addSeparator();
    for (int m : {5, 10, 15, 30, 60})
        addLead(QStringLiteral("提前 %1 分钟").arg(m), m);
    menu.addSeparator();
    connect(menu.addAction(QStringLiteral("删除")), &QAction::triggered, this,
            [this, row] { removeRow(row); });
    menu.exec(globalPos);
    m_menuOpen = false;
}

// ---- 几何与命中（T-091 变高行：条目自动换行，行高随行数增长） ----

int CalendarTodoPanel::textWrapWidth() const
{
    return width() - 42 - kTextRightReserve; // 左起文本区到右预留之间的换行宽
}

int CalendarTodoPanel::wrapLines(int row) const
{
    if (row < 0 || row >= m_items.size())
        return 1;
    const QFontMetrics rf(panelRowFont());
    const QRect bounds =
        rf.boundingRect(QRect(0, 0, textWrapWidth(), 10000),
                        Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                        m_items.at(row).text);
    return qMax(1, qRound(bounds.height() / qreal(rf.height())));
}

int CalendarTodoPanel::rowHeight(int row) const
{
    const QFontMetrics rf(panelRowFont());
    return qMax(kRowH, wrapLines(row) * rf.height() + 12);
}

void CalendarTodoPanel::rebuildRows()
{
    m_rowTops.resize(m_items.size() + 1);
    m_rowTops[0] = 0;
    for (int i = 0; i < m_items.size(); ++i)
        m_rowTops[i + 1] = m_rowTops[i] + rowHeight(i);
}

int CalendarTodoPanel::contentH() const
{
    return m_rowTops.isEmpty() ? 0 : m_rowTops.last();
}

int CalendarTodoPanel::rowAt(const QPoint &pos) const
{
    if (pos.x() < 0 || pos.x() >= width() || pos.y() < m_listTop
        || pos.y() >= m_listTop + m_listHeight)
        return -1;
    const int off = pos.y() - m_listTop + m_scrollY;
    for (int i = 0; i < m_items.size(); ++i)
        if (off >= m_rowTops.at(i) && off < m_rowTops.at(i + 1))
            return i;
    return -1;
}

QRect CalendarTodoPanel::rowRect(int row) const
{
    return QRect(0, m_listTop + m_rowTops.at(row) - m_scrollY, width(),
                 rowHeight(row));
}

QRect CalendarTodoPanel::scrollThumbRect() const
{
    const int content = contentH();
    if (content <= m_listHeight)
        return QRect(); // 不满一屏无滚动条
    const qreal ratio = qreal(m_listHeight) / content;
    const int thumbH = qMax(24, int(m_listHeight * ratio));
    const int thumbY = m_listTop + int(m_scrollY * ratio);
    return QRect(width() - kScrollW - 3, thumbY, kScrollW, thumbH);
}

void CalendarTodoPanel::clampScroll()
{
    const int listBottom = height() - kInputH;
    m_listTop = kTitleH;
    m_listHeight = listBottom - m_listTop;
    rebuildRows();
    m_scrollY = qBound(0, m_scrollY, qMax(0, contentH() - m_listHeight));
}

// ---- 绘制 ----

void CalendarTodoPanel::paintEvent(QPaintEvent *)
{
    // 胶囊命中表归本函数全权：每次重绘整体重建（滚动/条目增删后旧矩形成孤儿）
    m_remindChips.clear();
    // 常暗玻璃家族语境：底/描边取 Fluent token 深色套（原编辑器先例：浮在
    // 贴桌面玻璃日历之上，恒暗不随系统明暗）
    const FluentTokens t = fluentTheme(true);
    const QColor border{QColor(t.textPrimary)};
    QPainter g(this);
    g.setRenderHint(QPainter::Antialiasing);
    g.setCompositionMode(QPainter::CompositionMode_Source);
    g.fillRect(rect(), QColor(t.bgBase));
    g.setCompositionMode(QPainter::CompositionMode_SourceOver);
    g.setPen(QPen(QColor(border.red(), border.green(), border.blue(), 46), 1));
    g.setBrush(Qt::NoBrush);
    g.drawRect(QRectF(0.5, 0.5, width() - 1, height() - 1));

    QFont titleFont;
    titleFont.setFamilies({ QStringLiteral("SimSun"), QStringLiteral("Microsoft YaHei UI") });
    titleFont.setPixelSize(15);
    titleFont.setBold(true);
    g.setFont(titleFont);
    g.setPen(QColor(t.textPrimary));
    // 基线经 ascent 锚定（P-064 口径：禁"字号+手算偏移"，DPR 下会漂）
    g.drawText(QPoint(16, 14 + QFontMetrics(titleFont).ascent()),
               QStringLiteral("%1年%2月%3日 %4")
                   .arg(m_date.year())
                   .arg(m_date.month())
                   .arg(m_date.day())
                   .arg(ChineseCalendar::weekdayName(m_date)));

    // 关闭按钮（✓ 语义改为纯关闭：数据已即时落盘）。命中矩形先于摘要定位
    // 赋值（首帧几何就绪——2026-11-22 摘要链接实测坑同款次序）
    m_closeRect = QRect(width() - 42, 8, 28, 28);
    m_digestRect = QRect();
    if (!m_digestPath.isEmpty()) {
        QFont linkFont;
        linkFont.setFamilies({ QStringLiteral("SimSun"), QStringLiteral("Microsoft YaHei UI") });
        linkFont.setPixelSize(14);
        linkFont.setUnderline(true);
        const QString label = QStringLiteral("摘要»");
        const QFontMetrics lm(linkFont);
        const int linkW = lm.horizontalAdvance(label);
        m_digestRect = QRect(m_closeRect.left() - 8 - linkW, 8, linkW + 8, 28);
        g.setFont(linkFont);
        g.setPen(overlay::warmAccent());
        g.drawText(QPoint(m_digestRect.left(),
                          m_digestRect.top() + 14 + lm.ascent() - lm.descent() / 2),
                   label);
    }
    g.fillPath(roundedPath(QRectF(m_closeRect), 5), QColor(255, 255, 255, 60)); // 玻璃按压底
    QPen checkPen(overlay::warmAccent(), 2);
    checkPen.setCapStyle(Qt::RoundCap);
    checkPen.setJoinStyle(Qt::RoundJoin);
    g.setPen(checkPen);
    g.drawPolyline(QVector<QPoint>{ QPoint(m_closeRect.left() + 7, m_closeRect.top() + 14),
                                    QPoint(m_closeRect.left() + 12, m_closeRect.top() + 19),
                                    QPoint(m_closeRect.left() + 21, m_closeRect.top() + 8) });

    // ---- 代办列表（滚动裁剪；T-091 变高行：条目自动换行 + 滚动条） ----
    const QRect listRect(0, m_listTop, width(), m_listHeight);
    g.save();
    g.setClipRect(listRect);

    const QFont rowFont = panelRowFont();
    QFont chipFont = rowFont;
    chipFont.setPixelSize(12);
    const QFontMetrics cf(chipFont);

    if (m_items.isEmpty()) {
        g.setFont(rowFont);
        g.setPen(QColor(t.textPrimary).darker(150));
        g.drawText(listRect, Qt::AlignCenter,
                   QStringLiteral("还没有代办\n在下方输入或拖入文本；点「全天」可切换定时"));
    }

    for (int i = 0; i < m_items.size(); ++i) {
        const CalendarTaskItem &it = m_items.at(i);
        const QRect r = rowRect(i);
        const int cy = r.center().y();
        // 三色语义（T-089：白等待/绿完成/红超时；CalendarPaintUtils 唯一口径）
        const TodoVisualState st =
            todoVisualState(it, m_date, QDate::currentDate(), QTime::currentTime());
        const QColor stateColor = todoStateColor(st);

        // 复选框（点击切换完成）：框线/勾随状态色，行内垂直居中
        const QRect box(r.left() + 16, cy - 8, 16, 16);
        g.setPen(QPen(st == TodoVisualState::Waiting
                          ? QColor(t.textPrimary).darker(130)
                          : stateColor,
                      2));
        g.setBrush(Qt::NoBrush);
        g.drawRoundedRect(box, 4, 4);
        if (it.done) {
            QPen tick(stateColor, 2);
            tick.setCapStyle(Qt::RoundCap);
            g.setPen(tick);
            g.drawPolyline(QVector<QPoint>{ QPoint(box.left() + 3, box.top() + 8),
                                            QPoint(box.left() + 7, box.top() + 12),
                                            QPoint(box.left() + 13, box.top() + 3) });
        }

        // 右侧胶囊从右往左排（T-092 紧凑：内边距 8、胶囊间 4、距 × 4）：
        // × ｜ 时间 ｜ 提醒 ｜ 文本
        QString timeChip = it.time.isEmpty() ? QStringLiteral("全天") : it.time;
        QString remindChip = it.remindMinutes < 0 ? QStringLiteral("全局")
                            : it.remindMinutes == 0
                                ? QStringLiteral("不提醒")
                                : QStringLiteral("提前%1分").arg(it.remindMinutes);
        const int timeW = cf.horizontalAdvance(timeChip) + 8;
        const int remindW = cf.horizontalAdvance(remindChip) + 8;
        const QRect remindRect(width() - 14 - kXBtnW - 4 - timeW - 4 - remindW,
                               cy - kChipH / 2, remindW, kChipH);
        const QRect timeRect(remindRect.left() - 4 - timeW, cy - kChipH / 2, timeW, kChipH);

        // 提醒胶囊（每行恒展示，点击改提前量：-1=全局灰 / 0=不提醒灰 /
        // >0=暖橙）。命中矩形记表供 mousePress 精确查询
        g.setFont(chipFont);
        g.setPen(it.remindMinutes > 0 ? overlay::warmAccent()
                                      : QColor(150, 150, 150, 220));
        g.drawRoundedRect(remindRect, 4, 4);
        g.drawText(remindRect, Qt::AlignCenter, remindChip);
        if (!it.done)
            m_remindChips.insert(i, remindRect);

        // 时间胶囊
        g.setPen(QColor(t.textPrimary).darker(130));
        g.drawRoundedRect(timeRect, 4, 4);
        g.drawText(timeRect, Qt::AlignCenter, timeChip);

        // 删除按钮（×）
        const QRect xr(width() - 14 - kXBtnW, cy - 9, kXBtnW, 18);
        g.setPen(QColor(t.textPrimary).darker(160));
        g.drawLine(xr.left() + 5, xr.top() + 5, xr.right() - 5, xr.bottom() - 5);
        g.drawLine(xr.right() - 5, xr.top() + 5, xr.left() + 5, xr.bottom() - 5);

        // 文本（T-091：自动换行铺满行高，无省略——看不全靠滚动；三色语义：
        // 完成绿+删除线 / 超时红 / 等待白，与桌面格子同口径）
        QFont textFont = rowFont;
        if (it.done)
            textFont.setStrikeOut(true);
        g.setFont(textFont);
        g.setPen(it.done ? stateColor : (st == TodoVisualState::Overdue
                                            ? stateColor
                                            : QColor(t.textPrimary)));
        g.drawText(QRectF(42, r.top() + 5, textWrapWidth(), r.height() - 6),
                   Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, it.text);
    }
    g.restore();

    // 滚动条（T-091：内容超视口时右缘细条 + 可拖滑块）
    if (const QRect thumb = scrollThumbRect(); thumb.isValid()) {
        g.setPen(Qt::NoPen);
        g.setBrush(QColor(255, 255, 255, 24));
        g.drawRoundedRect(QRectF(width() - kScrollW - 3, m_listTop, kScrollW,
                                 m_listHeight),
                          3, 3);
        g.setBrush(m_scrollDrag ? QColor(255, 255, 255, 120) : QColor(255, 255, 255, 70));
        g.drawRoundedRect(QRectF(thumb), 3, 3);
    }

    // 输入行分隔线
    const int inputTop = height() - kInputH;
    g.setPen(QPen(QColor(border.red(), border.green(), border.blue(), 30), 1));
    g.drawLine(QPoint(0, inputTop), QPoint(width(), inputTop));
}

// ---- 交互（T-091：滚动条拖拽 + 变高行命中） ----

void CalendarTodoPanel::mousePressEvent(QMouseEvent *event)
{
    const QPoint p = event->pos();
    if (m_closeRect.contains(p)) {
        requestClose();
        return;
    }
    if (m_digestRect.isValid() && m_digestRect.contains(p)) {
        openDigestInNotepad(m_digestPath);
        return;
    }
    // 滚动条（T-091）：点滑块 = 开始拖拽（记偏移）；点轨道 = 滑块中心跳到点处
    const QRect thumb = scrollThumbRect();
    if (thumb.isValid() && p.x() >= width() - kScrollW - 5) {
        if (thumb.contains(p)) {
            m_scrollDrag = true;
            m_scrollDragOff = p.y() - thumb.top();
        } else {
            m_scrollDrag = true;
            m_scrollDragOff = thumb.height() / 2;
            mouseMoveEvent(event); // 复用移动逻辑即刻跳位
        }
        return;
    }
    const int row = rowAt(p);
    if (row < 0)
        return;
    const QRect r = rowRect(row);
    // × 删除（行内垂直范围）
    if (p.x() >= width() - 14 - kXBtnW - 2 && p.y() >= r.top() + 3
        && p.y() <= r.bottom() - 3) {
        if (event->button() == Qt::LeftButton)
            removeRow(row);
        return;
    }
    // 复选框切换完成
    if (p.x() >= 14 && p.x() <= 34 && p.y() >= r.top() + 3
        && p.y() <= r.bottom() - 3) {
        if (event->button() == Qt::LeftButton)
            toggleDone(row);
        return;
    }
    // 右键行体 → 提前量菜单（含删除入口）
    if (event->button() == Qt::RightButton) {
        showRemindMenu(row, event->globalPosition().toPoint());
        return;
    }
    // 左键行体：点在提醒胶囊上 → 同款菜单（可发现性）
    if (event->button() == Qt::LeftButton) {
        const QRect chip = m_remindChips.value(row);
        if (chip.isValid() && chip.adjusted(-3, -3, 3, 3).contains(p))
            showRemindMenu(row, event->globalPosition().toPoint());
    }
}

void CalendarTodoPanel::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_scrollDrag)
        return;
    const int content = contentH();
    if (content <= m_listHeight)
        return;
    const qreal ratio = qreal(m_listHeight) / content;
    const int y = event->pos().y() - m_scrollDragOff;
    m_scrollY = qBound(0, qRound((y - m_listTop) / ratio),
                       content - m_listHeight);
    m_remindChips.clear(); // 行矩形整体平移，命中表随重绘重建
    update();
}

void CalendarTodoPanel::mouseReleaseEvent(QMouseEvent *event)
{
    Q_UNUSED(event);
    m_scrollDrag = false;
    update();
}

void CalendarTodoPanel::wheelEvent(QWheelEvent *event)
{
    const int maxScroll = qMax(0, contentH() - m_listHeight);
    if (maxScroll == 0)
        return; // 不满一屏不滚动
    const int step = (event->angleDelta().y() < 0 ? 1 : -1) * kRowH * 2;
    m_scrollY = qBound(0, m_scrollY + step, maxScroll);
    m_remindChips.clear(); // 行矩形整体平移，命中表随重绘重建
    update();
}

void CalendarTodoPanel::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        requestClose();
        return;
    }
    if (event->modifiers() & Qt::ControlModifier && event->key() == Qt::Key_S) {
        requestClose(); // 旧习惯保留：数据已即时落盘，Ctrl+S 等价关闭
        return;
    }
    QWidget::keyPressEvent(event);
}

bool CalendarTodoPanel::event(QEvent *event)
{
    // 失焦即关（无缓冲状态，纯关闭）。m_menuOpen 护栏已收进 requestClose
    //（右键菜单打开期间 WindowDeactivate 先于菜单动作到达）
    if (event->type() == QEvent::WindowDeactivate && !m_closing)
        requestClose();
    return QWidget::event(event);
}

} // namespace poptools
