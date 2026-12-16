#include "ManualCommandCard.h"

#include "ui/theming/FluentTheme.h"
#include "ui/theming/Motion.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>

namespace goodybox {

ManualCommandCard::ManualCommandCard()
    : QWidget(nullptr, Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint)
{
    setObjectName("manualCommandCard");
    // 深色玻璃小卡固定深色档（常暗浮层，不随系统明暗切换；先例：capture
    // ToolBar 常暗玻璃面板）。配色一律 Fluent token（项目纪律：不写 hex）
    const FluentTokens t = fluentTheme(true);
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(10);

    auto *badge = new QLabel(QStringLiteral("管家"), this);
    badge->setStyleSheet(
        QStringLiteral("color:%1; font-weight:600; border:1px solid %1;"
                       " border-radius:6px; padding:2px 8px;")
            .arg(t.accentAmber));
    lay->addWidget(badge);

    m_edit = new QLineEdit(this);
    m_edit->setPlaceholderText(QStringLiteral("给管家派活：一句话交给它（Enter 提交，Esc 收起）"));
    m_edit->setFixedWidth(420);
    m_edit->installEventFilter(this);
    lay->addWidget(m_edit, 1);

    // 卡底=窗口基底 token、输入框=次级表面（focus 态底同款）；描边分走
    // 卡片描边/控件描边两档，文字走主文本档（失焦即收，避免常驻）；
    // 卡片圆角归 kRadiusOverlay=8 刻度（原 10px 游离）
    setStyleSheet(QStringLiteral(
        "#manualCommandCard { background:%1; border:1px solid %2;"
        " border-radius:8px; }"
        "QLineEdit { background:%3; color:%4; border:1px solid %5;"
        " border-radius:8px; padding:6px 10px; font-size:13px; }")
        .arg(t.bgBase, t.cardStroke, t.bgSubtle, t.textPrimary, t.ctrlBorder));
}

void ManualCommandCard::popup()
{
    show();
    // 开窗淡入 360ms 减速，与对话框同口径（系统减少动态时直入，见 motion::windowIn）
    motion::windowIn(this);
    raise();
    activateWindow();
    m_edit->setFocus();
    m_edit->selectAll();
}

void ManualCommandCard::dismiss()
{
    m_edit->clear();
    hide();
}

bool ManualCommandCard::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == m_edit && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape) {
            dismiss();
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            const QString text = m_edit->text().trimmed();
            if (text.isEmpty())
                return true;
            emit submitted(text);
            dismiss();
            return true;
        }
    }
    return QWidget::eventFilter(obj, event);
}

void ManualCommandCard::changeEvent(QEvent *event)
{
    // 失焦即收（头注释声明的交互；架构核对 2026-12-02 补实现）
    if (event->type() == QEvent::WindowDeactivate && isVisible())
        dismiss();
    QWidget::changeEvent(event);
}

void ManualCommandCard::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event); // 底色交给 QSS；保留入口便于后续画阴影
}

} // namespace goodybox
