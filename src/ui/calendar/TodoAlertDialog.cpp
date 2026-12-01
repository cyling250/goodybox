#include "TodoAlertDialog.h"

#include "CalendarPaintUtils.h" // 圆角矩形路径（S-03 模块内收敛）
#include "ui/ThemeColors.h"    // overlay::warmAccent（T-071 橙收敛）
#include "ui/theming/FluentTheme.h"

#include <QFontMetrics>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QTextLayout>

namespace goodybox {

namespace {
constexpr int kBtnH = 30;
constexpr int kBtnW = 96;
constexpr int kBtnGap = 8;

// 两行折行省略：QTextLayout 按宽断行，≤2 行装得下返回全文；装不下取前两行、
// 第二行末补省略号（画侧仍 WordWrap——两行均不超宽不会二次折行）
QString elidedTwoLines(const QString &text, const QFont &font, qreal width)
{
    QTextLayout layout(text, font);
    QTextOption opt;
    opt.setWrapMode(QTextOption::WordWrap);
    layout.setTextOption(opt);

    layout.beginLayout();
    for (int i = 0; i < 2; ++i) {
        QTextLine line = layout.createLine();
        if (!line.isValid())
            break;
        line.setLineWidth(width);
    }
    layout.endLayout();

    // 不设 boundingRect 时末行 textLength 为已消费长度：第二行 textStart +
    // textLength < 全文长度（行数 ≥2 且未覆盖全文）即还有剩余，需补省略号
    if (layout.lineCount() < 2)
        return text;
    const QTextLine first = layout.lineAt(0);
    const QTextLine second = layout.lineAt(1);
    if (second.textStart() + second.textLength() >= text.length())
        return text;
    const QString firstLine = text.mid(first.textStart(), first.textLength());
    const QString secondLine = text.mid(second.textStart(), second.textLength());
    return firstLine + QLatin1Char('\n')
           + QFontMetrics(font).elidedText(secondLine, Qt::ElideRight, width);
}
} // namespace

TodoAlertDialog::TodoAlertDialog(const QDate &date, const QTime &time, const QString &text,
                                 int remindLead, QWidget *parent)
    : QWidget(parent, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
    , m_date(date)
    , m_time(time)
    , m_text(text)
    , m_remindLead(remindLead)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowFlag(Qt::Tool, false);
    resize(kDialogSize);
}

void TodoAlertDialog::paintEvent(QPaintEvent *)
{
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

    // 标题行：铃铛语义用暖橙点睛
    QFont titleFont;
    titleFont.setFamilies({ QStringLiteral("SimSun"), QStringLiteral("Microsoft YaHei UI") });
    titleFont.setPixelSize(15);
    titleFont.setBold(true);
    g.setFont(titleFont);
    g.setPen(overlay::warmAccent());
    g.drawText(QPoint(16, 12 + QFontMetrics(titleFont).ascent()),
               QStringLiteral("⏰ 代办提醒"));

    // 时间行：11月30日 14:30 · 提前 15 分钟
    QFont metaFont;
    metaFont.setFamilies({ QStringLiteral("SimSun"), QStringLiteral("Microsoft YaHei UI") });
    metaFont.setPixelSize(13);
    g.setFont(metaFont);
    g.setPen(QColor(t.textPrimary).darker(130));
    const QString meta = QStringLiteral("%1月%2日 %3%4")
                             .arg(m_date.month())
                             .arg(m_date.day())
                             .arg(m_time.toString(QStringLiteral("HH:mm")))
                             .arg(m_remindLead > 0
                                      ? QStringLiteral(" · 提前 %1 分钟").arg(m_remindLead)
                                      : QString());
    g.drawText(QPoint(16, 38 + QFontMetrics(metaFont).ascent()), meta);

    // 内容：两行折行省略（原单行 elide 后永不换行，两行容量形同虚设）
    QFont textFont;
    textFont.setFamilies({ QStringLiteral("SimSun"), QStringLiteral("Microsoft YaHei UI") });
    textFont.setPixelSize(15);
    g.setFont(textFont);
    g.setPen(QColor(t.textPrimary));
    const QRect textRect(16, 64, width() - 32, 48);
    const QString elided = elidedTwoLines(m_text, textFont, textRect.width());
    g.drawText(textRect, Qt::AlignLeft | Qt::TextWordWrap, elided);

    // 按钮行：标记完成（暖橙底）/ 稍后 10 分钟 / 关闭（描边）
    const int btnY = height() - kBtnH - 14;
    m_doneRect = QRect(16, btnY, kBtnW, kBtnH);
    m_snoozeRect = QRect(m_doneRect.right() + kBtnGap, btnY, kBtnW, kBtnH);
    m_closeRect = QRect(m_snoozeRect.right() + kBtnGap, btnY, kBtnW, kBtnH);
    QFont btnFont;
    btnFont.setFamilies({ QStringLiteral("SimSun"), QStringLiteral("Microsoft YaHei UI") });
    btnFont.setPixelSize(13);
    g.setFont(btnFont);
    const QFontMetrics bf(btnFont);
    const auto drawBtn = [&](const QRect &r, const QString &label, bool filled) {
        g.setFont(btnFont);
        if (filled) {
            g.setPen(Qt::NoPen);
            g.setBrush(overlay::warmAccent());
            g.drawPath(roundedPath(QRectF(r), 5));
            g.setPen(QColor(30, 20, 10, 230));
        } else {
            g.setBrush(Qt::NoBrush);
            g.setPen(QPen(QColor(border.red(), border.green(), border.blue(), 60), 1));
            g.drawPath(roundedPath(QRectF(r), 5));
            g.setPen(QColor(t.textPrimary));
        }
        g.drawText(r, Qt::AlignCenter, label);
    };
    drawBtn(m_doneRect, QStringLiteral("标记完成"), true);
    drawBtn(m_snoozeRect, QStringLiteral("稍后10分钟"), false);
    drawBtn(m_closeRect, QStringLiteral("关闭"), false);
}

void TodoAlertDialog::mousePressEvent(QMouseEvent *event)
{
    const QPoint p = event->pos();
    if (m_doneRect.contains(p)) {
        emit completed();
        close();
        return;
    }
    if (m_snoozeRect.contains(p)) {
        emit snoozed();
        close();
        return;
    }
    if (m_closeRect.contains(p)) {
        emit dismissed();
        close();
        return;
    }
    QWidget::mousePressEvent(event);
}

void TodoAlertDialog::keyPressEvent(QKeyEvent *event)
{
    // Enter = 完成（最常见动作）、Esc = 关闭；无失焦自关（提醒要留在原地）
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        emit completed();
        close();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        emit dismissed();
        close();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace goodybox
