#include "SearchWindow.h"

#include "core/search/SearchEngine.h"
#include "core/search/SearchQuery.h"
#include "ui/theming/FluentTheme.h"
#include "ui/theming/Motion.h"

#include <QCursor>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QRect>
#include <QScreen>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace goodybox {

namespace {

// 条目数据角色：结果向量不进 model，直接把展示字段挂 item 上
constexpr int kPathRole = Qt::UserRole + 1;
constexpr int kDirRole = Qt::UserRole + 2;

// 结果行委托：上行文件名（Semibold），下行所在目录（中段省略）；选中态
// accentSoft 圆角底（QSS 层已把原生选中底透明化，选中绘制全在委托）
class ResultDelegate final : public QStyledItemDelegate
{
public:
    explicit ResultDelegate(const FluentTokens &t, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), m_t(t)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return {0, 46};
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt,
               const QModelIndex &idx) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (opt.state & QStyle::State_Selected) {
            QColor sel(QString::fromLatin1(m_t.accentSoft));
            QPainterPath rr;
            rr.addRoundedRect(opt.rect.adjusted(4, 1, -4, -1), 4, 4);
            p->fillPath(rr, sel);
        }
        const QRect r = opt.rect.adjusted(14, 4, -14, -4);
        const QString path = idx.data(kPathRole).toString();
        p->setFont(uiFluentFont(14, QFont::DemiBold));
        p->setPen(QColor(QString::fromLatin1(m_t.textPrimary)));
        p->drawText(r.adjusted(0, 0, 0, -19), Qt::AlignVCenter | Qt::AlignLeft,
                    QFileInfo(path).fileName());

        // 下行：所在目录（含盘符），中段省略防长路径挤出
        p->setFont(uiFluentFont(12));
        p->setPen(QColor(QString::fromLatin1(m_t.textTertiary)));
        const QFontMetrics fm(p->font());
        const QString dir = QFileInfo(path).path();
        p->drawText(r.adjusted(0, 21, 0, 0), Qt::AlignVCenter | Qt::AlignLeft,
                    fm.elidedText(dir, Qt::ElideMiddle, r.width() - 44));
        if (idx.data(kDirRole).toBool()) {
            p->drawText(r.adjusted(-40, 21, 0, 0), Qt::AlignVCenter | Qt::AlignRight,
                        QStringLiteral("目录"));
        }
        p->restore();
    }

private:
    FluentTokens m_t;
};

} // namespace

SearchWindow::SearchWindow(SearchEngine *engine, QWidget *parent)
    : QWidget(parent, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
    , m_engine(engine)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowFlag(Qt::Tool, false); // 任务栏不出现（托盘常驻应用惯例）
    setWindowTitle(QStringLiteral("GoodyBox 全局搜索"));
    resize(kWindowSize);

    const FluentTokens t = fluentTheme(true);
    // 输入框字号 14px=kFontBody 刻度（原 15px 游离）
    setStyleSheet(fluentInputQss(t) + fluentScrollBarQss(t)
                  + QStringLiteral(
                      "#globalSearchResults { background: transparent; border: none;"
                      " outline: none; }"
                      "#globalSearchResults::item { border: none; }"
                      "#globalSearchResults::item:selected { background: transparent; }"
                      "#globalSearchInput { padding: 9px 12px; font-size: 14px;"
                      " border-radius: 8px; }"
                      "#globalSearchStatus { color: %1; font-size: 12px; }")
                      .arg(QString::fromLatin1(t.textTertiary)));

    // 顶部输入框（焦点常驻：↑↓/回车/Esc 均经事件过滤在此接管）
    m_input = new QLineEdit(this);
    m_input->setObjectName("globalSearchInput");
    m_input->setPlaceholderText(
        QStringLiteral("搜索全盘文件…（path: 目录  ext: 后缀  size: 大小）"));
    m_input->installEventFilter(this);
    m_input->setGeometry(10, 10, width() - 20, 40);

    // 结果列表（委托自绘行；焦点策略 NoFocus 保持输入框持焦）
    m_list = new QListWidget(this);
    m_list->setObjectName("globalSearchResults");
    m_list->setFocusPolicy(Qt::NoFocus);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
    m_list->setItemDelegate(new ResultDelegate(t, this));
    m_list->setGeometry(10, 56, width() - 20, height() - 56 - 30);
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        m_list->setCurrentRow(m_list->row(it));
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *) { activateSelected(false); });

    // 底部状态行（引擎状态 ｜ 查询统计）
    m_status = new QLabel(this);
    m_status->setObjectName("globalSearchStatus");
    m_status->setGeometry(14, height() - 24, width() - 28, 16);

    // 边输边搜：120ms 防抖（打字不抖，停手即搜）
    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(120);
    connect(m_debounce, &QTimer::timeout, this, &SearchWindow::submitSearch);
    connect(m_input, &QLineEdit::textChanged, this, [this] {
        m_resultStats.clear();
        m_debounce->start();
        refreshStatus();
    });

    // 引擎接线：状态行 + 结果回投（跨线程队列信号）
    if (m_engine) {
        m_engineStatus = m_engine->currentStatus(); // 窗口晚于引擎建时不丢首帧
        connect(m_engine, &SearchEngine::statusChanged, this,
                [this](const QString &s) {
                    m_engineStatus = s;
                    refreshStatus();
                });
        connect(m_engine, &SearchEngine::searchFinished, this,
                [this](quint64 jobId, const QVector<FileSearchResult> &results,
                       qint64 totalMatches, qint64 elapsedMs, bool sizeTruncated) {
                    if (jobId != m_jobId)
                        return; // 过期结果丢弃（连打只认最新任务）
                    m_results = results;
                    m_list->clear();
                    for (const FileSearchResult &r : m_results) {
                        auto *item = new QListWidgetItem(m_list);
                        item->setData(kPathRole, r.path);
                        item->setData(kDirRole, r.isDir);
                    }
                    if (!m_results.isEmpty())
                        m_list->setCurrentRow(0);
                    m_resultStats = QStringLiteral("命中 %1 项 · %2 ms%3")
                                        .arg(totalMatches)
                                        .arg(elapsedMs)
                                        .arg(sizeTruncated
                                                 ? QStringLiteral("（size 扫描达上限）")
                                                 : QString());
                    refreshStatus();
                });
    }
    refreshStatus();
}

void SearchWindow::togglePopup()
{
    if (isVisible()) {
        hide();
        return;
    }
    // 光标所在屏上部居中（防副屏：screenAt 失败回退主屏，MainWindow 先例）
    const QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const QRect avail = screen->availableGeometry();
    move(avail.x() + (avail.width() - width()) / 2,
         avail.y() + qMin(96, qMax(24, avail.height() / 6)));
    show();
    raise();
    activateWindow();
    m_input->setFocus();
    m_input->selectAll();
    refreshStatus();
}

// T-146 Apple 动效：开窗淡入 360ms 减速（系统减少动态时直入，见 motion::windowIn）
void SearchWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    motion::windowIn(this);
}

void SearchWindow::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    // 玻璃底：bgCard 高不透明 + 1px cardStroke（贴屏浮层，alpha 语义色豁免
    // 十六进制禁令——色值全部来自 token，alpha 仅层次）
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const FluentTokens t = fluentTheme(true);
    QColor bg(QString::fromLatin1(t.bgCard));
    bg.setAlpha(246);
    QColor stroke(QString::fromLatin1(t.cardStroke));
    stroke.setAlpha(140);
    p.setPen(stroke);
    p.setBrush(bg);
    p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 8, 8);
}

bool SearchWindow::event(QEvent *event)
{
    if (event->type() == QEvent::WindowDeactivate)
        hide(); // 失焦即隐（Spotlight 惯例；Alt+Q 随时唤回）
    return QWidget::event(event);
}

bool SearchWindow::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == m_input && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        switch (ke->key()) {
        case Qt::Key_Down:
        case Qt::Key_PageDown: {
            const int step = ke->key() == Qt::Key_Down ? 1 : 7;
            const int row = qBound(0, m_list->currentRow() + step,
                                   qMax(0, m_list->count() - 1));
            if (m_list->count() > 0)
                m_list->setCurrentRow(row);
            return true;
        }
        case Qt::Key_Up:
        case Qt::Key_PageUp: {
            const int step = ke->key() == Qt::Key_Up ? 1 : 7;
            const int row = qBound(0, m_list->currentRow() - step,
                                   qMax(0, m_list->count() - 1));
            if (m_list->count() > 0)
                m_list->setCurrentRow(row);
            return true;
        }
        case Qt::Key_Return:
        case Qt::Key_Enter:
            activateSelected(ke->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier));
            return true;
        case Qt::Key_Escape:
            hide();
            return true;
        default:
            break;
        }
    }
    return QWidget::eventFilter(obj, event);
}

void SearchWindow::submitSearch()
{
    const QString text = m_input->text();
    const SearchQuery q = parseSearchQuery(text);
    if (text.trimmed().isEmpty() || q.isEmpty()) {
        m_results.clear();
        m_list->clear();
        m_resultStats.clear();
        refreshStatus();
        return;
    }
    if (!q.ok) {
        m_resultStats = q.error; // 语法错误直显（如 size: 数值不认识）
        refreshStatus();
        return;
    }
    m_jobId = m_engine ? m_engine->asyncSearch(text, 500) : 0;
}

void SearchWindow::refreshStatus()
{
    if (!m_engineStatus.isEmpty() || !m_resultStats.isEmpty()) {
        QString s;
        if (!m_resultStats.isEmpty())
            s = m_resultStats;
        if (!m_engineStatus.isEmpty())
            s = s.isEmpty() ? m_engineStatus : s + QStringLiteral(" ｜ ") + m_engineStatus;
        m_status->setText(s);
        return;
    }
    m_status->setText(QStringLiteral(
        "输入即搜 · 回车打开 · Shift/Ctrl+回车定位目录 · Esc 关闭"));
}

void SearchWindow::activateSelected(bool revealFolder)
{
    const int row = m_list->currentRow();
    if (row < 0 || row >= m_results.size())
        return;
    const FileSearchResult &r = m_results.at(row);
    if (revealFolder || r.isDir) {
        // explorer /select 定位文件本体；失败回退打开所在目录
        const QString native = QDir::toNativeSeparators(r.path);
        if (!QProcess::startDetached(QStringLiteral("explorer.exe"),
                                     {QStringLiteral("/select,") + native}))
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(r.path).path()));
    } else {
        QDesktopServices::openUrl(QUrl::fromLocalFile(r.path));
    }
    hide(); // 打开/定位后即藏（Alt+Q 唤回继续搜）
}

} // namespace goodybox
