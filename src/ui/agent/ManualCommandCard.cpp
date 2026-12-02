#include "ManualCommandCard.h"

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
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(10);

    auto *badge = new QLabel(QStringLiteral("管家"), this);
    badge->setStyleSheet(
        QStringLiteral("color:#e8a33d; font-weight:600; border:1px solid #e8a33d;"
                       " border-radius:6px; padding:2px 8px;"));
    lay->addWidget(badge);

    m_edit = new QLineEdit(this);
    m_edit->setPlaceholderText(QStringLiteral("给管家派活：一句话交给它（Enter 提交，Esc 收起）"));
    m_edit->setFixedWidth(420);
    m_edit->installEventFilter(this);
    lay->addWidget(m_edit, 1);

    // 深色玻璃小卡观感（对齐 Fluent 底座；失焦即收，避免常驻）
    setStyleSheet(QStringLiteral(
        "#manualCommandCard { background:#1a1e24; border:1px solid #2a2f37;"
        " border-radius:10px; }"
        "QLineEdit { background:#12161b; color:#d7dce3; border:1px solid #2a2f37;"
        " border-radius:8px; padding:6px 10px; font-size:13px; }"));
}

void ManualCommandCard::popup()
{
    show();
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
