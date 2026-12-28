#include "CalendarTodoPanel.h"

#include "CalendarPaintUtils.h" // 圆角矩形路径（S-03 模块内收敛）
#include <algorithm>

#include "core/calendar/CalendarTaskStore.h"
#include "core/calendar/ChineseCalendar.h"
#include "core/calendar/TodoScheduler.h" // kMaxLeadMinutes（提醒子菜单上限）
#include "ui/ThemeColors.h" // overlay::warmAccent（T-071 橙收敛）
#include "ui/theming/FluentTheme.h" // fluentPaletteDirection（方向真源缓存口）
#include "core/calendar/CalendarTheme.h" // 待办三色随方向主题

#include <QAccessible>
#include <QAction>
#include <QDateTime>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEasingCurve>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QStandardPaths>
#include <QTimeEdit>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVariantAnimation>
#include <QWheelEvent>

namespace goodybox {

namespace {
// 面板框架几何（本文件绘制与命中共用一套常量，禁散写字面量）
constexpr int kTitleH = 44;
constexpr int kInputH = 46;      // 标题输入行（含留白）
constexpr int kDescInputH = 84;  // 简介输入行：固定 4 行滚动块（T-100）
constexpr int kInputBlockH = kInputH + 6 + kDescInputH + 8; // 底部输入区总高
constexpr int kChipH = 18;  // 时间/提醒小胶囊高
constexpr int kXBtnW = 20;  // 行尾 × 命中区宽
constexpr int kEditBtnW = 20;   // ✏ 编辑钮命中区宽（T-100）
constexpr int kAllDayBtnW = 48; // 全天/定时切换钮宽（T-090；T-101 挤位收窄）
constexpr int kTimeEditW = 70;  // 时分选择器宽（T-090；T-101 挤位收窄）
constexpr int kRemindBtnW = 68; // 提醒钮宽（T-101：提醒设置下沉输入区）
constexpr int kScrollW = 6;     // 滚动条宽（T-091）
constexpr int kTitleMax = 10;   // 标题字数硬限（与 AI 托管口径一致，T-100）

// T-095 卡片几何：间距写在行自身外距（效果站纪律——项拿掉时外距一并收，
// 后面的项不跳）
constexpr int kCardVMargin = 5;   // 卡片上下外距
constexpr int kCardH = 36;        // 收起态卡片高（标题行）
constexpr int kCardRadius = 8;    // 卡片圆角
constexpr int kHandleW = 22;      // :: 把手命中区宽（高=整卡，≥44px 可点）
constexpr int kTitleXOff = 52;    // 卡内标题起点（把手 22 + 复选框 22 + 留 8）
constexpr int kDescPad = 12;      // 展开简介区上下留白合计
constexpr int kRowStep = kCardH + 2 * kCardVMargin; // 滚轮步长基准

// 三效果参数（donglang.linter.top 效果文档钉死值，requirements/20261201-
// todo-cards-effects.md；照抄不改）
constexpr int kAccDuration = 300;        // accordion：300ms ease-in-out
constexpr int kShiftDuration = 200;      // drag-reorder：让位/落下 200ms
constexpr qreal kLiftScale = 1.04;       // 拿起放大 1.04
constexpr int kFlyDuration = 260;        // swipe：飞出/弹回 260ms
constexpr qreal kCollapseK = 0.8;        // 收高时长 = 飞出时长 × 0.8
constexpr qreal kDismissThreshold = 0.4; // 滑过 40% 项宽算移除
constexpr qreal kFlickSpeed = 0.5;       // 快甩 ≥0.5px/ms 且 ≥40px

// 行基准字体（标题行绘制共用；简介 13px 同族派生）
QFont panelRowFont()
{
    return calendarContentFont(14);
}

// 缓动：accordion = CSS ease-in-out（cubic-bezier(0.42,0,0.58,1)）
QEasingCurve accordionEase()
{
    QEasingCurve c(QEasingCurve::BezierSpline);
    c.addCubicBezierSegment(QPointF(0.42, 0.0), QPointF(0.58, 1.0), QPointF(1.0, 1.0));
    return c;
}

// 缓动：让位/飞出/弹回/收高 = cubic-bezier(0.2, 0, 0, 1)
QEasingCurve motionEase()
{
    QEasingCurve c(QEasingCurve::BezierSpline);
    c.addCubicBezierSegment(QPointF(0.2, 0.0), QPointF(0.0, 1.0), QPointF(1.0, 1.0));
    return c;
}

// 待办标题输入框：支持把选中文本/文件拖进来直接作为代办内容（T-090 用户
// 需求"支持拖动的文本框"）。QLineEdit 原生只接文本拖放且行为随平台浮动，
// 显式接管：文本 → 整体替换（拖入=新代办语义），文件 → 取文件名（去扩展名
// 前不动，空白分隔多文件）
class DropLineEdit : public QLineEdit
{
public:
    using QLineEdit::QLineEdit;
    // Esc 回调：返回是否已消费（R3-1 X2：编辑态取消不关窗，非编辑态透传给
    // 面板关窗）。未消费时事件交还基类——QLineEdit 不识别 Esc 会 ignore，
    // 继续向父级（面板）传播，分层 Esc 才可达
    std::function<bool()> onEsc;

protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape && onEsc && onEsc()) {
            event->accept();
            return;
        }
        QLineEdit::keyPressEvent(event);
    }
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

// 简介输入行（T-098 引入；T-100 起为输入区第二行的固定构件，不再作卡片
// 行内浮层）：回车=确认（不换行），Shift+Enter=换行，Esc=取消（onCommit/
// onCancel 回调，无 Q_OBJECT 的免 moc 风格，同上方 DropLineEdit）
class DescEditor : public QPlainTextEdit
{
public:
    using QPlainTextEdit::QPlainTextEdit;
    std::function<void()> onCommit;
    std::function<void()> onCancel;

protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape) { // Esc = 取消（编辑态退出，不关面板）
            if (onCancel)
                onCancel();
            event->accept();
            return;
        }
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
            && !(event->modifiers() & Qt::ShiftModifier)) { // 回车 = 确认不换行
            if (onCommit)
                onCommit();
            event->accept();
            return;
        }
        // Shift+Enter（与其它键）走基类换行；自动换行由 WidgetWidth 承担
        QPlainTextEdit::keyPressEvent(event);
    }
};
// 提醒钮文案（T-101：底部输入区提醒钮与卡片胶囊同一口径）
static QString remindLabel(int minutes)
{
    if (minutes < 0)
        return QStringLiteral("全局");
    if (minutes == 0)
        return QStringLiteral("不提醒");
    return QStringLiteral("提前%1分").arg(minutes);
}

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
    // T-122：AI 条目用户不可见——展示视图过滤（写路径 mutateItems 为全量
    // 读改写，ai 条目不丢；agent 经 MCP 自管；visibleItems 单一出口，批4）
    m_items = visibleItems(m_items);
    clampScroll();

    // 底部输入区两行（T-100 改版）：第一行 = 标题（≤10 字硬限，可拖入）｜
    // 全天/定时 ｜ 时分选择器；第二行 = 简介固定 4 行滚动块。标题行与简介行
    // 回车都是确认；简介 Shift+Enter 换行。编辑态由 beginEdit 回填（卡片只
    // 留 ✏ 按钮，不再原地编辑）。新增态空输入回车 = 关窗（快速收尾路径）
    const FluentTokens t = fluentTheme(true);
    const QString darkQss = QStringLiteral(
        "background: %1; color: %2; border: none; font: 13px %3; "
        "selection-background-color: %4;")
        .arg(t.bgSubtle, t.textPrimary, calendarContentFontFamilyQss(), t.accent);
    m_input = new DropLineEdit(this);
    m_input->setObjectName("calendarTodoInput");
    m_input->setFrame(false);
    m_input->setAcceptDrops(true);
    m_input->setMaxLength(kTitleMax); // 标题 ≤10 字硬限（与 AI 托管口径一致）
    m_input->setPlaceholderText(QStringLiteral("标题（≤10 字，可拖入文本/文件）"));
    m_input->setToolTip(
        QStringLiteral("回车保存；细节写进下方简介框（Shift+Enter 换行）"));
    m_input->setStyleSheet(
        QStringLiteral("QLineEdit#calendarTodoInput { %1 padding: 8px 12px; }").arg(darkQss));

    m_descInput = new DescEditor(this);
    m_descInput->setObjectName("calendarTodoDescInput");
    m_descInput->setFrameShape(QFrame::NoFrame);
    m_descInput->setPlaceholderText(QStringLiteral("请输入任务简介，按下Shift+Enter换行"));
    m_descInput->setStyleSheet(QStringLiteral(
        "QPlainTextEdit { background: rgba(255,255,255,12); color: rgba(236,236,236,225);"
        " border: none; font: 13px %1; selection-background-color: rgba(90,140,200,120); }")
        .arg(calendarContentFontFamilyQss()));

    m_allDayBtn = new QToolButton(this);
    m_allDayBtn->setCheckable(true);
    m_allDayBtn->setChecked(true); // 默认全天
    m_allDayBtn->setText(QStringLiteral("全天"));
    m_allDayBtn->setToolTip(QStringLiteral("点一下切换成「定时」，可选小时和分钟"));
    // 多参 arg() 按占位符名次取参：占位符连续编号且与实参个数相等（P-118）
    m_allDayBtn->setStyleSheet(
        QStringLiteral("QToolButton { %1 border: 1px solid rgba(255,255,255,40);"
                       " border-radius: 4px; padding: 4px 8px; }"
                       " QToolButton:checked { color: %2; }")
            .arg(darkQss, overlay::warmAccent().name()));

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

    // 提醒钮（T-101：提醒设置下沉输入区——点击弹选项菜单，选项与行右键
    // 菜单同源；新增态作下一条的提前量，编辑态随回车落盘）
    m_remindBtn = new QToolButton(this);
    m_remindBtn->setText(remindLabel(m_inputRemind));
    m_remindBtn->setToolTip(QStringLiteral("提前提醒：选提前量，回车保存生效"));
    m_remindBtn->setStyleSheet(
        QStringLiteral("QToolButton { %1 border: 1px solid rgba(255,255,255,40);"
                       " border-radius: 4px; padding: 4px 4px; }")
            .arg(darkQss));

    const int descTop = height() - 8 - kDescInputH;
    const int rowH = kInputH - 14;
    const int rowTop = descTop - 6 - rowH;
    const int clusterW = kRemindBtnW + 6 + kAllDayBtnW + 6 + kTimeEditW;
    m_input->setGeometry(8, rowTop, width() - 16 - clusterW - 6, rowH);
    m_timeEdit->setGeometry(width() - 8 - kTimeEditW, rowTop, kTimeEditW, rowH);
    m_allDayBtn->setGeometry(width() - 8 - kTimeEditW - 6 - kAllDayBtnW, rowTop,
                             kAllDayBtnW, rowH);
    m_remindBtn->setGeometry(width() - 8 - kTimeEditW - 6 - kAllDayBtnW - 6 - kRemindBtnW,
                             rowTop, kRemindBtnW, rowH);
    m_descInput->setGeometry(8, descTop, width() - 16, kDescInputH);
    connect(m_allDayBtn, &QToolButton::toggled, this,
            [this](bool allDay) { setTimedMode(!allDay); });
    connect(m_remindBtn, &QToolButton::clicked, this,
            [this] { showInputRemindMenu(); });
    connect(m_input, &QLineEdit::returnPressed, this, &CalendarTodoPanel::confirmInput);
    // 子类回调挂接（成员声明为基类指针——子类在本文件匿名命名空间内）
    // Esc 消费判定（R3-1 X2）：编辑态取消编辑不关窗（原语义）；非编辑态不
    // 消费，事件透传给面板 keyPressEvent 走分层 Esc（拖拽取消/编辑取消/关窗）
    static_cast<DropLineEdit *>(m_input)->onEsc = [this]() -> bool {
        if (m_editingRow < 0)
            return false;
        cancelEdit();
        return true;
    };
    static_cast<DescEditor *>(m_descInput)->onCommit = [this] { confirmInput(); };
    static_cast<DescEditor *>(m_descInput)->onCancel = [this] { cancelEdit(); };

    // 空标题提示单飞定时器（R3-1 X1）：可重入提示下"每次捕获当时值当基线"
    // 不成立——2s 窗口内二次触发会把提示态当干净态固化（残留）。单飞定时器
    // 是标准做法：首次触发捕获一次干净基线，重入只续窗；到期统一还原基线
    m_titleHintTimer.setSingleShot(true);
    connect(&m_titleHintTimer, &QTimer::timeout, this, [this] {
        if (m_input) {
            m_input->setPlaceholderText(m_titleHintPh);
            m_input->setStyleSheet(m_titleHintCss);
        }
        m_titleHintActive = false;
    });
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

// 程序化时间回填（T-100 编辑态）：不发 toggled、不预填当前时刻——条目原
// 时间原样呈现
void CalendarTodoPanel::setTimeFields(const QString &time)
{
    QSignalBlocker blocker(m_allDayBtn);
    const bool timed = !time.isEmpty();
    m_allDayBtn->setChecked(!timed);
    m_allDayBtn->setText(timed ? QStringLiteral("定时") : QStringLiteral("全天"));
    m_timeEdit->setEnabled(timed);
    if (timed) {
        const QTime t = QTime::fromString(time, QStringLiteral("HH:mm"));
        m_timeEdit->setTime(t.isValid() ? t : QTime(9, 0));
    }
}

void CalendarTodoPanel::requestClose()
{
    // 菜单在开时一律忽略关闭请求（外点钩子把菜单项点击也判为"点外"；关窗
    // 等菜单收起后用户下一次意图）。数据即时落盘，编辑态未保存的稿随关窗
    // 丢弃（Enter 才落，语义见 confirmInput）
    if (m_closing || m_menuOpen)
        return;
    m_closing = true;
    close();
}

// ---- 展示口径 ----

QString CalendarTodoPanel::itemKey(int row) const
{
    const CalendarTaskItem &it = m_items.at(row);
    return it.id.isEmpty() ? QStringLiteral("#%1").arg(it.text) : it.id;
}

QString CalendarTodoPanel::displayTitle(int row) const
{
    return m_items.at(row).displayTitle(); // 旧档 title 空回退 text（唯一口径）
}

bool CalendarTodoPanel::reducedMotion() const
{
    // 系统"减少动态"（全部动画直达终态，功能不阉割）：口径已收编至
    // FluentTheme::fluent::clientAreaAnimationEnabled() 单一出处
    //（探测失败按允许动画，与 TranslateCard/OcrPanel 先例同口径）
    return !fluent::clientAreaAnimationEnabled();
}

void CalendarTodoPanel::announce(const QString &msg)
{
    // 读屏提示尽力而为：活跃才发，值变更事件承载数据
    if (QAccessible::isActive())
        QAccessible::updateAccessibility(new QAccessibleValueChangeEvent(this, msg));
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
    // T-122：AI 条目用户不可见——展示视图过滤（写路径 mutateItems 为全量
    // 读改写，ai 条目不丢；agent 经 MCP 自管；visibleItems 单一出口，批4）
    m_items = visibleItems(m_items);
    clampScroll();
    m_xRects.clear();
    m_editRects.clear();
    m_descMeasure.clear(); // 简介排版缓存随数据变更失效（失效口径唯一入口，R3-1 X3）
    m_descScroll.clear();  // 块内滚动偏移随数据变更重置（编辑/删除后回到顶部）
    update();              // 只重绘本窗（无边框小窗自绘，不涉桌面画布）
    if (m_onChanged)
        m_onChanged(); // 宿主重绘桌面格子（done 划线态）
}

// 底部输入区唯一确认口（标题行/简介行回车共用）。新增态：追加一条；编辑态
//（T-100）：替换原条目——同 id 原位更新保序（完成态不动；时间/提前量变更才
// 复位 notified），等效"删旧写新"但条目位置与勾选态不丢。提醒走提醒钮（T-101）
void CalendarTodoPanel::confirmInput()
{
    // 时间来自右侧定时器（T-090）：全天态 = 无时间；定时态 = 选择器 HH:mm。
    // T-095：title 与 text 同值写入（title 是卡片标题，text 保持旧口径兼容）
    const QString s = m_input->text().trimmed();
    const QString desc = m_descInput->toPlainText();
    const QString time = m_timeEdit->isEnabled()
                             ? m_timeEdit->time().toString(QStringLiteral("HH:mm"))
                             : QString();
    const int remind = m_inputRemind;
    // 空标题拦截的可见反馈：占位文案临时换提示 + errText 占位色，2s 后还原
    //（announce 只达读屏，普通用户需要看得见的解释）。捕获"当时"的占位/样式
    // 当还原基线在可重入提示下不成立（R3-1 X1：2s 窗口内二次触发，第一次
    // 定时器还原到干净态、第二次却把占位还原成提示文案——残留），改单飞
    // 提示态：首次触发记一次干净基线，重入只续窗，基线保持最初干净态
    const auto showTitleRequired = [this] {
        if (!m_titleHintActive) {           // 首次：记干净基线并施加提示态
            m_titleHintActive = true;
            m_titleHintPh = m_input->placeholderText();
            m_titleHintCss = m_input->styleSheet();
            const FluentTokens t = fluentTheme(uiColorSchemeDark());
            m_input->setStyleSheet(m_titleHintCss + QStringLiteral(
                "QLineEdit#calendarTodoInput { placeholder-color: %1; }").arg(t.errText));
            m_input->setPlaceholderText(QStringLiteral("标题不能为空"));
        }
        m_titleHintTimer.start(2000);       // 重入只续窗（基线保持最初干净态）
    };
    if (m_editingRow >= 0) {
        if (s.isEmpty()) {
            announce(QStringLiteral("标题不能为空，按 Esc 取消编辑"));
            showTitleRequired();
            m_input->setFocus();
            return;
        }
        const int row = m_editingRow;
        mutateItems([&s, &desc, &time, row, remind](QVector<CalendarTaskItem> &items) {
            const int at = visibleRowToStoreIndex(items, row); // 可见行 → 全量下标（跳过 ai）
            if (at < 0)
                return;
            CalendarTaskItem &it = items[at];
            it.text = s;
            it.title = s;
            it.description = desc; // 空串 = 清除简介
            if (it.time != time || it.remindMinutes != remind) {
                it.time = time; // 时间/提前量变了允许按新参数再提醒
                it.remindMinutes = remind;
                it.notified = false;
            }
        });
        cancelEdit();
        announce(QStringLiteral("已保存修改"));
        return;
    }
    if (s.isEmpty()) {
        if (desc.trimmed().isEmpty())
            requestClose(); // 全空回车 = 快速关闭
        else {
            announce(QStringLiteral("标题不能为空"));
            showTitleRequired();
        }
        return;
    }
    mutateItems([&s, &desc, &time, remind](QVector<CalendarTaskItem> &items) {
        CalendarTaskItem item;
        item.text = s;
        item.title = s;
        item.time = time;
        item.description = desc;
        item.remindMinutes = remind; // T-101：新增也可在底部定提前量
        items.append(item);
    });
    m_input->clear();
    m_descInput->clear();
    setInputRemind(-1); // 提醒钮回默认（跟随全局）
    m_input->setFocus();
}

// ---- 编辑模式（T-100：卡片 ✏ → 输入区回填，回车保存替换原条目） ----

void CalendarTodoPanel::beginEdit(int row)
{
    if (row < 0 || row >= m_items.size() || m_drag.active)
        return;
    if (m_editingRow == row) {
        m_input->setFocus();
        return; // 已在编辑本条：仅聚焦
    }
    const CalendarTaskItem &it = m_items.at(row);
    m_editingRow = row;
    m_input->setText(it.displayTitle());
    m_descInput->setPlainText(it.description);
    setTimeFields(it.time);
    setInputRemind(it.remindMinutes);
    m_input->setPlaceholderText(
        QStringLiteral("正在编辑（回车保存，Esc 取消）"));
    m_cursorRow = row;
    update(); // 编辑行描边高亮
    announce(QStringLiteral("正在编辑 %1，修改后按回车保存").arg(displayTitle(row)));
    m_input->setFocus();
    m_input->selectAll();
}

void CalendarTodoPanel::cancelEdit()
{
    if (m_editingRow < 0)
        return;
    m_editingRow = -1;
    m_input->clear();
    m_descInput->clear();
    setTimeFields(QString());
    setInputRemind(-1);
    m_input->setPlaceholderText(QStringLiteral("标题（≤10 字，可拖入文本/文件）"));
    update();
    m_input->setFocus();
}

void CalendarTodoPanel::toggleDone(int row)
{
    if (row < 0 || row >= m_items.size())
        return;
    mutateItems([row](QVector<CalendarTaskItem> &items) {
        const int at = visibleRowToStoreIndex(items, row); // 可见行 → 全量下标（跳过 ai）
        if (at >= 0)
            items[at].done = !items[at].done; // 取消完成不重置 notified（防过期补弹）
    });
}

void CalendarTodoPanel::removeRow(int row)
{
    if (row < 0 || row >= m_items.size())
        return;
    // 行内动画表按行下标索引：删除会使后方下标前移——先把进行中的动画整表
    // 落终态（罕见并发：滑走收高中该行命中已锁、拖拽中整表锁定），再删数据
    if (m_editingRow == row)
        cancelEdit(); // 删的就是编辑行：编辑态一并退出（稿件不落）
    for (auto it = m_accAnims.begin(); it != m_accAnims.end(); ++it) {
        if (it.value()) {
            it.value()->stop();
            it.value()->deleteLater();
        }
    }
    m_accAnims.clear();
    m_accHeights.clear(); // 落终态：展开键保留 → settled 高度即刻生效
    clearShifts();
    mutateItems([row](QVector<CalendarTaskItem> &items) {
        const int at = visibleRowToStoreIndex(items, row); // 可见行 → 全量下标（跳过 ai）
        if (at >= 0)
            items.removeAt(at);
    });
    if (m_cursorRow == row)
        m_cursorRow = -1;
    else if (m_cursorRow > row)
        --m_cursorRow;
    if (m_editingRow > row)
        --m_editingRow; // 编辑行下标随删除前移（==row 已在上面 cancelEdit 退出）
    announce(QStringLiteral("已删除"));
}

void CalendarTodoPanel::reorderRows(int from, int to)
{
    if (from < 0 || from >= m_items.size() || to < 0 || to >= m_items.size() || from == to)
        return;
    mutateItems([&](QVector<CalendarTaskItem> &items) {
        // to = 移除拖起项后的插入下标（dropIndexFor 口径）；按可见行换算，
        // ai 隐藏条目不参与重排（T-122 过滤后行号与全量下标错位）
        reorderVisibleRow(items, from, to);
    });
    if (m_cursorRow == from)
        m_cursorRow = to;
    announce(QStringLiteral("已落位到第 %1 项").arg(to + 1));
}

void CalendarTodoPanel::setRowRemind(int row, int remindMinutes)
{
    if (row < 0 || row >= m_items.size())
        return;
    mutateItems([row, remindMinutes](QVector<CalendarTaskItem> &items) {
        const int at = visibleRowToStoreIndex(items, row); // 可见行 → 全量下标（跳过 ai）
        if (at < 0)
            return;
        items[at].remindMinutes = remindMinutes;
        items[at].notified = false; // 提醒参数变了，允许按新参数再提醒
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
            [this, row] { startDismiss(row, 0); }); // × 同款滑走动画（T-095）
    menu.exec(globalPos);
    m_menuOpen = false;
}


// 底部输入区提醒钮（T-101：提醒设置下沉，与右键菜单同一份选项；应用目标
// 是输入区挂的条目——编辑态=编辑行（回车随确认落盘），新增态=下一条新增）
void CalendarTodoPanel::showInputRemindMenu()
{
    m_menuOpen = true;
    QMenu menu(this);
    const auto addLead = [&](const QString &label, int value) {
        QAction *a = menu.addAction(label);
        a->setCheckable(true);
        a->setChecked(m_inputRemind == value);
        connect(a, &QAction::triggered, this,
                [this, value] { setInputRemind(value); });
    };
    menu.addAction(QStringLiteral("提前提醒"))->setEnabled(false);
    addLead(QStringLiteral("跟随全局默认"), -1);
    addLead(QStringLiteral("不提醒"), 0);
    menu.addSeparator();
    for (int m : {5, 10, 15, 30, 60})
        addLead(QStringLiteral("提前 %1 分钟").arg(m), m);
    menu.exec(QCursor::pos());
    m_menuOpen = false;
}

void CalendarTodoPanel::setInputRemind(int minutes)
{
    m_inputRemind = minutes;
    m_remindBtn->setText(remindLabel(minutes));
    announce(remindLabel(minutes));
}

// ---- 卡片几何（行 = 卡片 + 上下外距；动画行高走插值表） ----

int CalendarTodoPanel::descLines(int row, int *lineH) const
{
    if (row < 0 || row >= m_items.size())
        return 0;
    QFont f = panelRowFont();
    f.setPixelSize(13);
    const QFontMetrics fm(f);
    if (lineH)
        *lineH = fm.height();
    const int wrapW = width() - 16 - kTitleXOff - 14; // 卡两侧边距 + 标题缩进
    // 排版结果缓存（R3-1 X3）：展开动画每帧经 rebuildRows 重跑全部展开行，
    // 300ms 内同一段描述要重复排版 ~60 次——纯计算缓存（同输入同输出，行为
    // 等价）。失效口径见 m_descMeasure 成员注释：宽固定无 resizeEvent，
    // mutateItems 末尾清空即覆盖全部数据变更
    const QString &desc = m_items.at(row).description;
    const QString key = desc + QLatin1Char('|') + QString::number(wrapW);
    const auto hit = m_descMeasure.constFind(key);
    if (hit != m_descMeasure.constEnd())
        return hit->first;
    const QRect bounds =
        fm.boundingRect(QRect(0, 0, wrapW, 10000),
                        Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                        desc);
    const int lines = qMax(1, qRound(bounds.height() / qreal(fm.height())));
    m_descMeasure.insert(key, {lines, fm.height()});
    return lines;
}

// 简介区高度固定 4 行（T-098 用户指示：编辑器为带滚动条的固定 4 行文本块，
// 超出部分在编辑器内滚动——不再随内容长高）
int CalendarTodoPanel::descHeight(int row) const
{
    int lh = 0;
    descLines(row, &lh);
    constexpr int kDescLines = 4;
    return kDescLines * lh + kDescPad;
}

bool CalendarTodoPanel::isExpanded(int row) const
{
    return row >= 0 && row < m_items.size() && m_expandedKeys.contains(itemKey(row));
}

int CalendarTodoPanel::settledCardHeight(int row) const
{
    int h = kCardH;
    if (isExpanded(row))
        h += descHeight(row);
    return h;
}

int CalendarTodoPanel::cardHeight(int row) const
{
    int base = m_accHeights.contains(row) ? qRound(m_accHeights.value(row))
                                          : settledCardHeight(row);
    if (row == m_dismissRow && m_collapseK < 1.0)
        base = qRound(base * m_collapseK); // 收高中
    return qMax(0, base);
}

int CalendarTodoPanel::rowHeight(int row) const
{
    const int h = cardHeight(row) + 2 * kCardVMargin;
    if (row == m_dismissRow && m_collapseK < 1.0)
        return qRound(h * m_collapseK); // 外距一并收：删项后无跳（效果站纪律）
    return h;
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

QRect CalendarTodoPanel::cardRect(int row) const
{
    const QRect r = rowRect(row);
    return QRect(8, r.top() + kCardVMargin, width() - 16, cardHeight(row));
}

int CalendarTodoPanel::rowShift(int row) const
{
    return qRound(m_rowShift.value(row));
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
    const int listBottom = height() - kInputBlockH;
    m_listTop = kTitleH;
    m_listHeight = listBottom - m_listTop;
    rebuildRows();
    m_scrollY = qBound(0, m_scrollY, qMax(0, contentH() - m_listHeight));
}

// ---- accordion（300ms ease-in-out；收起播完才摘展开键） ----

void CalendarTodoPanel::toggleExpand(int row)
{
    if (row < 0 || row >= m_items.size())
        return;
    const QString key = itemKey(row);
    const bool expanded = m_expandedKeys.contains(key);
    const int fromH = cardHeight(row);
    m_cursorRow = row;
    if (expanded) {
        // 收起：动画到只剩标题高，播完才真摘键（finishAccAnim 内）
        startAccAnim(row, fromH, kCardH, false);
        announce(QStringLiteral("已收起：%1").arg(displayTitle(row)));
    } else {
        m_expandedKeys.insert(key); // 先挂键（终态口径），动画从收起高起步
        startAccAnim(row, fromH, settledCardHeight(row), true);
        announce(QStringLiteral("已展开：%1").arg(displayTitle(row)));
    }
    update();
}

void CalendarTodoPanel::startAccAnim(int row, int fromH, int toH, bool expanding)
{
    if (QVariantAnimation *old = m_accAnims.take(row)) { // 动画中再点：从当前高度掉头
        old->stop();
        old->deleteLater();
    }
    const QString key = itemKey(qBound(0, row, m_items.size() - 1)); // 键先行号：动画中行号可能漂
    auto settle = [this, row, key, expanding]() {
        if (expanding)
            m_accHeights.remove(row); // 终态由 isExpanded 口径接手
        else
            m_expandedKeys.remove(key); // 收起播完才真关（键先行号防错摘）
        m_accHeights.remove(row);
        rebuildRows();
        update();
    };
    if (reducedMotion() || fromH == toH) { // 减少动态：直达终态
        settle();
        return;
    }
    auto *a = new QVariantAnimation(this);
    a->setDuration(kAccDuration);
    a->setEasingCurve(accordionEase());
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    connect(a, &QVariantAnimation::valueChanged, this,
            [this, row, fromH, toH](const QVariant &v) {
                m_accHeights.insert(row, fromH + (toH - fromH) * v.toReal());
                rebuildRows();
                update();
            });
    connect(a, &QVariantAnimation::finished, this, settle);
    m_accAnims.insert(row, a);
    a->start();
}

// ---- drag-reorder（拖动只位移；落手才重排+清位移，同帧） ----

void CalendarTodoPanel::beginDrag(int row, int grabDy, bool keyboard)
{
    if (row < 0 || row >= m_items.size() || m_drag.active)
        return;
    m_cursorRow = row;
    m_drag.active = true;
    m_drag.row = row;
    m_drag.grabDy = grabDy;
    m_drag.keyboard = keyboard;
    m_drag.dragY = m_rowTops.at(row);
    m_drag.target = row;
    if (reducedMotion()) {
        m_lift = kLiftScale; // 减少动态：不播放大，但拿起照常
    } else if (!m_liftAnim) {
        m_liftAnim = new QVariantAnimation(this);
        m_liftAnim->setDuration(kShiftDuration);
        m_liftAnim->setEasingCurve(motionEase());
        m_liftAnim->setStartValue(1.0);
        m_liftAnim->setEndValue(kLiftScale);
        connect(m_liftAnim, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &v) {
                    m_lift = v.toReal();
                    update();
                });
        m_liftAnim->start();
    }
    announce(QStringLiteral("已拿起：%1").arg(displayTitle(row)));
    applyShiftTargets();
    update();
}

int CalendarTodoPanel::dropIndexFor(int draggedRow) const
{
    const qreal center = m_drag.dragY + cardHeight(draggedRow) / 2.0;
    int t = 0;
    for (int j = 0; j < m_items.size(); ++j) {
        if (j == draggedRow)
            continue;
        // 让位中点穿越判定（含当前位移——收敛趋稳，效果站同法）
        const qreal mid = m_rowTops.at(j) + rowHeight(j) / 2.0 + rowShift(j);
        if (center > mid)
            ++t;
    }
    return t;
}

void CalendarTodoPanel::startShiftAnim(int row, qreal to)
{
    const qreal from = m_rowShift.value(row);
    m_rowShiftTarget.insert(row, to);
    if (reducedMotion()) { // 减少动态：让位直达
        m_rowShift.insert(row, to);
        update();
        return;
    }
    if (QVariantAnimation *old = m_shiftAnims.take(row)) {
        old->stop();
        old->deleteLater();
    }
    auto *a = new QVariantAnimation(this);
    a->setDuration(kShiftDuration);
    a->setEasingCurve(motionEase());
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    connect(a, &QVariantAnimation::valueChanged, this,
            [this, row, from, to](const QVariant &v) {
                m_rowShift.insert(row, from + (to - from) * v.toReal());
                update();
            });
    connect(a, &QVariantAnimation::finished, this, [this, row, to]() {
        if (m_rowShiftTarget.value(row) == to && to == 0)
            m_rowShift.remove(row); // 归零到位后清表（拖拽取消路径的收尾）
        m_shiftAnims.remove(row);
        update();
    });
    m_shiftAnims.insert(row, a);
    a->start();
}

void CalendarTodoPanel::applyShiftTargets()
{
    const int n = m_items.size();
    if (n == 0 || !m_drag.active)
        return;
    m_drag.target = dropIndexFor(m_drag.row);
    const qreal H = rowHeight(m_drag.row);
    for (int j = 0; j < n; ++j) {
        if (j == m_drag.row)
            continue;
        qreal to = 0;
        if (j < m_drag.row && j >= m_drag.target)
            to = H; // 让出拖起项的整槽（含外距）
        else if (j > m_drag.row && j <= m_drag.target)
            to = -H;
        if (m_rowShiftTarget.value(j) == to)
            continue;
        startShiftAnim(j, to); // 让位 200ms cubic-bezier(0.2,0,0,1)
    }
    update();
}

void CalendarTodoPanel::updateDrag(const QPoint &pos)
{
    const qreal local = pos.y() - m_listTop + m_scrollY - m_drag.grabDy;
    const qreal maxTop = qMax<qreal>(0, contentH() - rowHeight(m_drag.row));
    m_drag.dragY = qBound<qreal>(0.0, local, maxTop);
    applyShiftTargets();
    update();
}

void CalendarTodoPanel::keyboardMove(int steps)
{
    if (!m_drag.active || !m_drag.keyboard)
        return;
    const int n = m_items.size();
    m_drag.target = qBound(0, m_drag.target + steps, n - 1);
    applyShiftTargets();
    announce(QStringLiteral("移动到第 %1 项").arg(m_drag.target + 1));
    update();
}

void CalendarTodoPanel::clearShifts()
{
    for (auto it = m_shiftAnims.begin(); it != m_shiftAnims.end(); ++it) {
        if (*it) {
            (*it)->stop();
            (*it)->deleteLater();
        }
    }
    m_shiftAnims.clear();
    m_rowShift.clear();
    m_rowShiftTarget.clear();
}

void CalendarTodoPanel::finishDrag(bool commit)
{
    if (!m_drag.active)
        return;
    const int from = m_drag.row;
    const int to = m_drag.target;
    if (m_liftAnim) {
        m_liftAnim->stop();
        m_liftAnim->deleteLater();
        m_liftAnim = nullptr;
    }
    m_lift = 1.0;
    m_drag = DragState{};
    if (commit && to >= 0 && to != from) {
        clearShifts();      // 落手：改顺序与清位移同帧（不闪）
        reorderRows(from, to);
    } else {
        if (reducedMotion()) {
            clearShifts(); // 取消/原位：直达
        } else {
            // 弹回：非零位移动画回 0（finished 分支自行清表）
            for (auto it = m_rowShiftTarget.cbegin(); it != m_rowShiftTarget.cend(); ++it)
                if (it.value() != 0)
                    startShiftAnim(it.key(), 0);
            m_rowShiftTarget.clear();
        }
        announce(commit ? QStringLiteral("已放回原位") : QStringLiteral("已取消拖拽"));
    }
    update();
}

// ---- swipe-dismiss（跟手无过渡；松手飞出/弹回；× 同款） ----

void CalendarTodoPanel::beginSwipe(int row, const QPoint &pos)
{
    m_swipe = SwipeState{};
    m_swipe.row = row;
    m_swipe.startX = pos.x();
    m_swipe.startY = pos.y();
    m_swipe.pending = true;
    m_swipe.lastMs = QDateTime::currentMSecsSinceEpoch();
    m_swipe.lastX = pos.x();
}

void CalendarTodoPanel::updateSwipe(const QPoint &pos)
{
    if (m_swipe.abandoned)
        return;
    const qreal dx = pos.x() - m_swipe.startX;
    const qreal dy = pos.y() - m_swipe.startY;
    if (!m_swipe.decided) {
        // 横滑认定（效果站口径）：位移 >6px 且 |dx|>|dy|；dy 更大当竖滚放弃
        if (qAbs(dx) <= 6 && qAbs(dy) <= 6)
            return;
        if (qAbs(dx) > qAbs(dy))
            m_swipe.decided = true;
        else {
            m_swipe.abandoned = true;
            return;
        }
    }
    m_swipe.dx = dx;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 dt = now - m_swipe.lastMs;
    if (dt > 0) {
        m_swipe.velocity = (pos.x() - m_swipe.lastX) / qreal(dt);
        m_swipe.lastMs = now;
        m_swipe.lastX = pos.x();
    }
    update(); // 跟手：translate 无过渡，透明度随滑比例降（paint 时算）
}

void CalendarTodoPanel::settleSwipe()
{
    const int row = m_swipe.row;
    const qreal dx = m_swipe.dx;
    const qreal v = m_swipe.velocity;
    m_swipe.pending = false;
    if (row < 0 || row >= m_items.size()) {
        m_swipe = SwipeState{};
        return;
    }
    const qreal cardW = cardRect(row).width();
    const bool sameDir = (dx > 0 && v > 0) || (dx < 0 && v < 0);
    const bool flick = qAbs(v) >= kFlickSpeed && sameDir && qAbs(dx) >= 40;
    if (qAbs(dx) >= kDismissThreshold * cardW || flick)
        startDismiss(row, dx); // 过线/快甩 → 飞出→收高→删
    else
        startFlyBack();        // 未过线 → 弹回原位
}

qreal CalendarTodoPanel::swipeAlphaOf(qreal dx, qreal cardW) const
{
    // 满一项宽降到 0.4（共降 0.6，封顶）
    return 1.0 - qMin(0.6, 0.6 * qAbs(dx) / qMax<qreal>(1.0, cardW));
}

int CalendarTodoPanel::swipeDismissRow() const
{
    if (m_dismissRow >= 0)
        return m_dismissRow; // 飞出/收高/弹回中的行（命中锁定）
    return m_swipe.decided ? m_swipe.row : -1;
}

void CalendarTodoPanel::startDismiss(int row, qreal fromDx)
{
    if (row < 0 || row >= m_items.size())
        return;
    m_swipe = SwipeState{};
    m_dismissRow = row;
    m_flying = true;
    const qreal cardW = cardRect(row).width();
    const qreal targetDx = (fromDx >= 0 ? 1.0 : -1.0) * (cardW + 40); // 项宽+40px
    const qreal startAlpha = swipeAlphaOf(fromDx, cardW);
    auto resetAndRemove = [this, row]() {
        m_dismissRow = -1;
        m_flyDx = 0;
        m_flyAlpha = 1.0;
        m_collapseK = 1.0;
        removeRow(row); // 删除播报在 removeRow 内统一 announce
    };
    if (reducedMotion()) {
        // 减少动态：跟手照常，松手直接到位
        m_dismissRow = -1;
        m_flyDx = 0;
        m_flyAlpha = 1.0;
        m_collapseK = 1.0;
        removeRow(row);
        announce(QStringLiteral("已删除"));
        update();
        return;
    }
    auto *a = new QVariantAnimation(this);
    a->setDuration(kFlyDuration);
    a->setEasingCurve(motionEase());
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    connect(a, &QVariantAnimation::valueChanged, this,
            [this, fromDx, targetDx, startAlpha](const QVariant &v) {
                const qreal k = v.toReal();
                m_flyDx = fromDx + (targetDx - fromDx) * k;
                m_flyAlpha = startAlpha * (1.0 - k);
                update();
            });
    connect(a, &QVariantAnimation::finished, this, [this, resetAndRemove]() {
        // 飞出完成 → 高度收 0（260 × 0.8 = 208ms）→ 才从数据里拿掉
        m_flying = false;
        auto *c = new QVariantAnimation(this);
        c->setDuration(qRound(kFlyDuration * kCollapseK));
        c->setEasingCurve(motionEase());
        c->setStartValue(1.0);
        c->setEndValue(0.0);
        connect(c, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            m_collapseK = v.toReal();
            rebuildRows(); // 行高随收高实时缩（含外距），下方项平滑上移
            update();
        });
        connect(c, &QVariantAnimation::finished, this, resetAndRemove);
        c->start();
    });
    a->start();
}

void CalendarTodoPanel::startFlyBack()
{
    const int row = m_swipe.row;
    const qreal fromDx = m_swipe.dx;
    m_swipe = SwipeState{};
    if (row < 0 || row >= m_items.size())
        return;
    m_dismissRow = row; // 弹回期间同样锁定命中（m_flying=false = 不删）
    m_flying = false;
    const qreal cardW = cardRect(row).width();
    const qreal startAlpha = swipeAlphaOf(fromDx, cardW);
    if (reducedMotion()) {
        m_dismissRow = -1;
        update();
        return;
    }
    auto *a = new QVariantAnimation(this);
    a->setDuration(kFlyDuration);
    a->setEasingCurve(motionEase());
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    connect(a, &QVariantAnimation::valueChanged, this,
            [this, fromDx, startAlpha](const QVariant &v) {
                const qreal k = v.toReal();
                m_flyDx = fromDx * (1.0 - k);
                m_flyAlpha = startAlpha + (1.0 - startAlpha) * k;
                update();
            });
    connect(a, &QVariantAnimation::finished, this, [this]() {
        m_dismissRow = -1;
        m_flyDx = 0;
        m_flyAlpha = 1.0;
        update();
    });
    a->start();
}

// ---- 绘制 ----

void CalendarTodoPanel::paintEvent(QPaintEvent *)
{
    // 胶囊/×/✏ 命中表归本函数全权：每次重绘整体重建（滚动/条目增删后旧矩形成孤儿）
    m_xRects.clear();
    m_editRects.clear();
    // 常暗玻璃家族语境：底/描边取 Fluent token 深色套（浮在贴桌面玻璃日历
    // 之上，恒暗不随系统明暗）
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

    const QFont titleFont = calendarContentFont(15, true);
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
        QFont linkFont = calendarContentFont(14);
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

    // ---- 代办卡片列表（滚动裁剪；拖拽/滑走行最后画——置顶不被邻居盖） ----
    const QRect listRect(0, m_listTop, width(), m_listHeight);
    g.save();
    g.setClipRect(listRect);

    const QFont rowFont = panelRowFont();
    QFont chipFont = rowFont;
    chipFont.setPixelSize(12);
    const QFontMetrics cf(chipFont);
    QFont descFont = rowFont;
    descFont.setPixelSize(13);

    if (m_items.isEmpty()) {
        g.setFont(rowFont);
        g.setPen(QColor(t.textPrimary).darker(150));
        g.drawText(listRect, Qt::AlignCenter,
                   QStringLiteral("还没有代办\n在下方输入标题与简介，回车添加；点「全天」可切换定时"));
    }

    // 单卡绘制：delta 位移 / alpha 透明度 / lift 抬起缩放 / dragging 阴影档。
    // 卡内容整体裁进圆角框——accordion 与收高动画中简介随之显露/裁没。
    // 三色语义随方向主题（本面板恒暗语境，固定取深色套；CalendarPaintUtils
    // 唯一口径，2026-12-10 四方向落地起色值随 CalendarTheme 主题表）
    const CalendarThemeTokens stateTok =
        calendarThemeTokens(fluentPaletteDirection(), true);
    auto paintCard = [&](int row, QPointF delta, qreal alpha, qreal lift, bool dragging) {
        const CalendarTaskItem &it = m_items.at(row);
        const QRect card = cardRect(row);
        const QRectF frame(card);
        const TodoVisualState st =
            todoVisualState(it, m_date, QDate::currentDate(), QTime::currentTime());
        const QColor stateColor = todoStateColor(st, stateTok);

        g.save();
        if (alpha < 1.0)
            g.setOpacity(qMax(0.0, alpha));
        g.translate(delta);
        if (dragging || lift > 1.0)
            g.fillPath(roundedPath(frame.translated(0, 3), kCardRadius),
                       QColor(0, 0, 0, dragging ? 90 : 60)); // 抬起阴影（不随缩放）
        if (lift > 1.0) { // 抬起放大 1.04：绕卡片中心整体缩放
            const QPointF c = frame.center();
            g.translate(c);
            g.scale(lift, lift);
            g.translate(-c);
        }
        // 卡底与描边（恒暗玻璃家族：白 8~10% 提亮一档，语义色走描边/文字）
        g.fillPath(roundedPath(frame, kCardRadius), QColor(255, 255, 255, dragging ? 22 : 14));
        QColor stroke = QColor(255, 255, 255, 30);
        if (st == TodoVisualState::Done)
            stroke = QColor(stateColor.red(), stateColor.green(), stateColor.blue(), 90);
        else if (st == TodoVisualState::Overdue)
            stroke = QColor(stateColor.red(), stateColor.green(), stateColor.blue(), 90);
        g.setPen(QPen(stroke, 1));
        g.setBrush(Qt::NoBrush);
        g.drawPath(roundedPath(frame.adjusted(0.5, 0.5, -0.5, -0.5), kCardRadius));
        g.setClipping(true);
        g.setClipPath(roundedPath(frame, kCardRadius));

        // 键盘光标环（↑↓ 选择锚点；拖拽中不画）
        if (row == m_cursorRow && !m_drag.active) {
            g.setPen(QPen(QColor(t.accent), 1));
            g.drawPath(roundedPath(frame.adjusted(1.5, 1.5, -1.5, -1.5), kCardRadius - 1));
        }

        const int cy = card.top() + kCardH / 2;

        // :: 拖拽把手（两列三点；命中区 = 卡左缘整条）
        QColor dot(QColor(t.textPrimary));
        dot.setAlpha(95);
        g.setPen(Qt::NoPen);
        g.setBrush(dot);
        for (int cx : {card.left() + 9, card.left() + 15})
            for (int dy : {-6, 0, 6})
                g.drawEllipse(QPointF(cx, cy + dy), 1.5, 1.5);

        // 复选框（点击切换完成）：框线/勾随状态色
        const QRect box(card.left() + kHandleW + 6, cy - 8, 16, 16);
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

        // 右侧胶囊从右往左排（T-092 紧凑口径；T-100 加 ✏）：× ｜ ✏ ｜ 提醒 ｜
        // 时间 ｜ 标题
        QString timeChip = it.time.isEmpty() ? QStringLiteral("全天") : it.time;
        QString remindChip = it.remindMinutes < 0 ? QStringLiteral("全局")
                            : it.remindMinutes == 0
                                ? QStringLiteral("不提醒")
                                : QStringLiteral("提前%1分").arg(it.remindMinutes);
        const int timeW = cf.horizontalAdvance(timeChip) + 8;
        const int remindW = cf.horizontalAdvance(remindChip) + 8;
        const QRect xRect(card.right() - 10 - kXBtnW, cy - 9, kXBtnW, 18);
        const QRect editRect(xRect.left() - 4 - kEditBtnW, cy - 9, kEditBtnW, 18);
        const QRect remindRect(editRect.left() - 4 - remindW, cy - kChipH / 2, remindW, kChipH);
        const QRect timeRect(remindRect.left() - 4 - timeW, cy - kChipH / 2, timeW, kChipH);
        // 命中表只记稳定行（位移中的行 press 已锁，记了也是孤儿）
        const bool stable = delta.isNull() && alpha >= 1.0 && !dragging;
        if (stable)
            m_xRects.insert(row, xRect);
        if (stable)
            m_editRects.insert(row, editRect);

        g.setFont(chipFont);
        g.setPen(it.remindMinutes > 0 ? overlay::warmAccent()
                                      : QColor(150, 150, 150, 220));
        g.drawRoundedRect(remindRect, 4, 4);
        g.drawText(remindRect, Qt::AlignCenter, remindChip);
        g.setPen(QColor(t.textPrimary).darker(130));
        g.drawRoundedRect(timeRect, 4, 4);
        g.drawText(timeRect, Qt::AlignCenter, timeChip);

        // ×（点击 = 同款滑走动画后删除）
        g.setPen(QColor(t.textPrimary).darker(160));
        g.drawLine(xRect.left() + 5, xRect.top() + 5, xRect.right() - 5, xRect.bottom() - 5);
        g.drawLine(xRect.right() - 5, xRect.top() + 5, xRect.left() + 5, xRect.bottom() - 5);

        // ✏（点击 = 回填输入区进入编辑，T-100）：斜杆笔——杆 + 笔尖两笔；
        // 编辑中行高亮为 accent 提示当前编辑对象
        g.setPen(row == m_editingRow ? QColor(t.accent)
                                     : QColor(t.textPrimary).darker(160));
        g.drawLine(editRect.left() + 6, editRect.bottom() - 6,
                   editRect.right() - 5, editRect.top() + 4);
        g.drawLine(editRect.left() + 4, editRect.bottom() - 4,
                   editRect.left() + 8, editRect.bottom() - 8);

        // 标题（单行省略；完成绿+删除线 / 超时红 / 等待白）
        QFont textFont = rowFont;
        if (it.done)
            textFont.setStrikeOut(true);
        g.setFont(textFont);
        g.setPen(it.done ? stateColor
                         : (st == TodoVisualState::Overdue ? stateColor
                                                           : QColor(t.textPrimary)));
        const QFontMetrics tfm(textFont);
        const int titleW = remindRect.left() - 6 - (card.left() + kTitleXOff);
        const QString elided =
            tfm.elidedText(displayTitle(row), Qt::ElideRight, qMax(40, titleW));
        g.drawText(QPoint(card.left() + kTitleXOff,
                          cy - tfm.height() / 2 + tfm.ascent()),
                   elided);

        // 简介区（展开态只读展示；T-100 起编辑统一下沉输入区——点卡片右上
        // ✏ 回填修改，不再原地写）。超 4 行块内滚动（T-117）：绘制整体上移
        // m_descScroll 偏移，卡体圆角裁剪即视口（wheelEvent 里同口径钳位）
        if (isExpanded(row)) {
            const QRect descArea(card.left() + kTitleXOff, card.top() + kCardH,
                                 card.width() - kTitleXOff - 12,
                                 card.height() - kCardH);
            g.setFont(descFont);
            if (it.description.isEmpty()) {
                // 占位引导文字：darker(160)≈#9F9F9F 对卡底 5.1:1（AA），原 darker(220) 仅 2.9:1 接近隐形
                g.setPen(QColor(t.textPrimary).darker(160));
                g.drawText(descArea.adjusted(0, 4, 0, -4),
                           Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                           QStringLiteral("简介为空——点右上 ✏ 填写标题与简介"));
            } else {
                // 简介正文随方向主题（T-136/T-137：原硬编码 (236,236,236) 只在
                // 墨玉底成立，四方向下随 Fluent 深色套文字基色）
                QColor descColor = QColor(t.textPrimary);
                descColor.setAlpha(205);
                g.setPen(descColor);
                int lh = 0;
                const int lines = descLines(row, &lh);
                const int visible = qMax(0, descArea.height() - kDescPad);
                const int maxOff = qMax(0, lines * lh - visible);
                const int off = qBound(0, m_descScroll.value(itemKey(row), 0), maxOff);
                // 简介视口相交裁剪（T-118 追加）：偏移上移后文字不得越过标题行
                g.setClipRect(descArea, Qt::IntersectClip);
                g.drawText(QRect(descArea.left(), descArea.top() + 4 - off,
                                 descArea.width(), 10000),
                           Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                           it.description);
            }
        }
        g.restore();
    };

    const int lockedDrag = m_drag.active ? m_drag.row : -1;
    const int lockedSwipe = m_swipe.decided ? m_swipe.row : -1;
    const int lockedDismiss = m_dismissRow;

    for (int i = 0; i < m_items.size(); ++i) {
        if (i == lockedDrag || i == lockedSwipe || i == lockedDismiss)
            continue; // 锁定行最后画（置顶）
        paintCard(i, QPointF(0, rowShift(i)), 1.0, 1.0, false);
    }
    // 滑走跟手行：translate 无过渡 + 透明度随滑比例降
    if (lockedSwipe >= 0) {
        const qreal cw = cardRect(lockedSwipe).width();
        paintCard(lockedSwipe, QPointF(m_swipe.dx, 0),
                  swipeAlphaOf(m_swipe.dx, cw), 1.0, false);
    }
    // 飞出/弹回行（m_collapseK 已进 cardRect 几何）
    if (lockedDismiss >= 0 && lockedDismiss != lockedSwipe)
        paintCard(lockedDismiss, QPointF(m_flyDx, 0), m_flyAlpha, 1.0, false);
    // 拖起行：跟指针 + 抬起放大 + 阴影
    if (lockedDrag >= 0) {
        const QRect base = cardRect(lockedDrag);
        const qreal vy = m_listTop + m_drag.dragY - m_scrollY + kCardVMargin;
        paintCard(lockedDrag, QPointF(0, vy - base.top()), 1.0, m_lift, true);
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

    // 输入区分隔线（T-112 归位：两行输入区后旧 height()-kInputH 落进简介
    // 编辑器中间，透过其半透明背景显形成灰线——输入区顶缘应与列表视口底
    // 缘同源，见 updateGeometry 的 listBottom）
    const int inputTop = height() - kInputBlockH;
    g.setPen(QPen(QColor(border.red(), border.green(), border.blue(), 30), 1));
    g.drawLine(QPoint(0, inputTop), QPoint(width(), inputTop));
}

// ---- 交互 ----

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
    if (row == swipeDismissRow() || m_drag.active)
        return; // 动画锁定行 / 拿起期间整表锁定
    const QRect card = cardRect(row);
    // × 删除（命中表；点击 = 同款滑走动画后删除，T-095）
    if (m_xRects.value(row).adjusted(-2, -2, 2, 2).contains(p)) {
        if (event->button() == Qt::LeftButton)
            startDismiss(row, 0);
        return;
    }
    // ✏ 编辑（T-100）：回填输入区进入编辑态（回车保存替换原条目，Esc 取消）
    if (m_editRects.value(row).adjusted(-2, -2, 2, 2).contains(p)) {
        if (event->button() == Qt::LeftButton)
            beginEdit(row);
        return;
    }
    // 复选框切换完成（仅标题行区间——卡体留给点击展开/横滑）
    if (event->button() == Qt::LeftButton
        && p.x() >= card.left() + kHandleW && p.x() <= card.left() + kHandleW + 26
        && p.y() >= card.top() && p.y() <= card.top() + kCardH) {
        toggleDone(row);
        return;
    }
    // :: 把手（卡左缘整条）→ 拖拽换位
    if (event->button() == Qt::LeftButton
        && p.x() >= card.left() - 2 && p.x() <= card.left() + kHandleW + 4) {
        beginDrag(row, p.y() - rowRect(row).top(), false);
        return;
    }
    // 右键行体 → 提前量菜单（含删除入口；T-101 保留不变——胶囊点击已下沉
    // 到底部输入区提醒钮）
    if (event->button() == Qt::RightButton) {
        showRemindMenu(row, event->globalPosition().toPoint());
        return;
    }
    // 左键行体：横滑意图 / 未滑动即点击（卡片胶囊为纯展示，T-101 起不点击）
    if (event->button() == Qt::LeftButton) {
        beginSwipe(row, p);
        m_pressPos = p;
    }
}

void CalendarTodoPanel::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint p = event->pos();
    if (m_scrollDrag) {
        const int content = contentH();
        if (content <= m_listHeight)
            return;
        const qreal ratio = qreal(m_listHeight) / content;
        const int y = p.y() - m_scrollDragOff;
        m_scrollY = qBound(0, qRound((y - m_listTop) / ratio), content - m_listHeight);
        m_xRects.clear();
        m_editRects.clear();
        update();
        return;
    }
    if (m_drag.active) {
        if (!m_drag.keyboard)
            updateDrag(p);
        return;
    }
    if (m_swipe.pending) {
        updateSwipe(p);
        return;
    }
}

void CalendarTodoPanel::mouseReleaseEvent(QMouseEvent *event)
{
    Q_UNUSED(event);
    m_scrollDrag = false;
    if (m_drag.active) {
        finishDrag(true); // 落手：一次性重排（拖动全程未动数据）
        return;
    }
    if (m_swipe.pending) {
        if (m_swipe.decided) {
            settleSwipe(); // 过 40% 项宽/快甩 → 飞出；否则弹回
        } else {
            // 未滑动 = 点击：标题行/简介区开合简介（T-100 起简介区只读，
            // 编辑走卡片右上 ✏ → 输入区）
            const int row = m_swipe.row;
            m_swipe = SwipeState{};
            if (row >= 0 && row < m_items.size()) {
                m_cursorRow = row;
                toggleExpand(row);
            }
        }
        update();
        return;
    }
    update();
}

void CalendarTodoPanel::wheelEvent(QWheelEvent *event)
{
    if (m_drag.active)
        return; // 拖拽中容器滚动不处理（效果站约束：先 destroy/结束拖拽）
    // 展开简介区块内滚动优先（T-117）：光标落在展开卡简介视口且内容超高时，
    // 滚轮驱动块内偏移（钳位口径与 paintCard 的绘制平移一致），吃掉本次滚轮
    const QPoint p = event->position().toPoint();
    const int hoverRow = rowAt(p);
    if (hoverRow >= 0 && isExpanded(hoverRow)) {
        const QRect card = cardRect(hoverRow);
        const QRect descArea(card.left() + kTitleXOff, card.top() + kCardH,
                             card.width() - kTitleXOff - 12,
                             card.height() - kCardH);
        if (descArea.contains(p)) {
            int lh = 0;
            const int lines = descLines(hoverRow, &lh);
            const int visible = qMax(0, descArea.height() - kDescPad);
            const int maxOff = qMax(0, lines * lh - visible);
            if (maxOff > 0) {
                const QString key = itemKey(hoverRow);
                const int step = (event->angleDelta().y() < 0 ? 1 : -1) * kRowStep * 2;
                m_descScroll.insert(key, qBound(0, m_descScroll.value(key, 0) + step, maxOff));
                update();
                return;
            }
        }
    }
    const int maxScroll = qMax(0, contentH() - m_listHeight);
    if (maxScroll == 0)
        return; // 不满一屏不滚动
    const int step = (event->angleDelta().y() < 0 ? 1 : -1) * kRowStep * 2;
    m_scrollY = qBound(0, m_scrollY + step, maxScroll);
    m_xRects.clear();
    m_editRects.clear();
    update();
}

void CalendarTodoPanel::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        if (m_drag.active) {
            finishDrag(false); // 拿起态 Esc = 取消归位，不关窗
            return;
        }
        if (m_editingRow >= 0) {
            cancelEdit(); // 编辑态 Esc = 取消编辑，不关窗（输入控件未持焦点路径）
            return;
        }
        requestClose();
        return;
    }
    if (event->modifiers() & Qt::ControlModifier && event->key() == Qt::Key_S) {
        requestClose(); // 旧习惯保留：数据已即时落盘，Ctrl+S 等价关闭
        return;
    }
    if (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down) {
        const int d = event->key() == Qt::Key_Up ? -1 : 1;
        if (m_drag.active && m_drag.keyboard) {
            keyboardMove(d); // 键盘拿起态：↑↓ 换位
            return;
        }
        m_cursorRow = m_cursorRow < 0
                          ? 0
                          : qBound(0, m_cursorRow + d, m_items.size() - 1);
        if (m_cursorRow >= 0 && m_cursorRow < m_items.size())
            announce(displayTitle(m_cursorRow));
        update();
        return;
    }
    if (event->key() == Qt::Key_Space) {
        if (m_drag.active && m_drag.keyboard) {
            finishDrag(true); // 键盘放下
            return;
        }
        if (!m_drag.active && m_cursorRow >= 0 && m_cursorRow < m_items.size())
            beginDrag(m_cursorRow, 0, true); // 键盘拿起
        return;
    }
    if (event->key() == Qt::Key_Delete && !m_drag.active && m_cursorRow >= 0
        && m_cursorRow < m_items.size()) {
        const QString name = displayTitle(m_cursorRow);
        startDismiss(m_cursorRow, 0); // 键盘删除 = 同款滑走动画
        announce(QStringLiteral("已删除：%1").arg(name));
        return;
    }
    QWidget::keyPressEvent(event);
}

bool CalendarTodoPanel::event(QEvent *event)
{
    // 失焦即关（无缓冲状态，纯关闭）。m_menuOpen 护栏已收进 requestClose
    //（右键菜单打开期间 WindowDeactivate 先于菜单动作到达）；简介编辑器
    // 在 requestClose 内先提交
    if (event->type() == QEvent::WindowDeactivate && !m_closing)
        requestClose();
    return QWidget::event(event);
}

} // namespace goodybox
