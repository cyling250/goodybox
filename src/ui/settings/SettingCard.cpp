#include "SettingCard.h"

#include <QLabel>
#include <QHBoxLayout>
#include <QPainter>

namespace goodybox {

namespace {

// ⓘ 信息图标（T-137：描述小字退役后的悬停提示载体）：QPainter 画圆环 +
// info 点划——矢量绘制非 emoji，色随主题经 setInfoIconColor 重设
QPixmap renderInfoIcon(const QColor &c, qreal dpr)
{
    const int side = qRound(14 * dpr);
    QPixmap pm(side, side);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(c, 1.2));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(7, 7), 6.0, 6.0); // 外环
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawEllipse(QPointF(7, 4.7), 1.0, 1.0); // info 点
    p.setPen(QPen(c, 1.6, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(7, 6.9), QPointF(7, 9.9)); // info 杆
    return pm;
}

} // namespace

SettingCard::SettingCard(const QString &title, const QString &desc, QWidget *parent)
    : QWidget(parent)
    , m_desc(desc)
{
    setObjectName("settingCard");
    setAttribute(Qt::WA_StyledBackground); // hover 底色经窗口 QSS 生效

    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(16, 12, 16, 12); // 单行密度对齐 Win11 卡片（T-137 小字退役）
    lay->setSpacing(8);

    // 标题行：标题 + 可选 ⓘ 图标（悬停出描述全文 tooltip）。图标紧贴标题
    // 文字（T-137b 用户批注：不是贴在右侧尾随控件旁）——标题行内部弹性
    // 收口在图标之后，卡片级弹性由 titleRow 本体承担
    auto *titleRow = new QWidget(this);
    auto *titleLay = new QHBoxLayout(titleRow);
    titleLay->setContentsMargins(0, 0, 0, 0);
    titleLay->setSpacing(6);
    m_title = new QLabel(title, titleRow);
    m_title->setObjectName("settingCardTitle");
    titleLay->addWidget(m_title);
    if (!desc.isEmpty()) {
        // tooltip 走富文本让长描述自动折行（QToolTip 纯文本不折行）
        setToolTip(QStringLiteral("<p style='white-space:pre-wrap'>%1</p>")
                       .arg(desc.toHtmlEscaped()));
        m_infoIcon = new QLabel(titleRow);
        m_infoIcon->setPixmap(renderInfoIcon(QColor(150, 150, 150),
                                             devicePixelRatioF()));
        m_infoIcon->setToolTip(toolTip()); // 图标本体也吃悬停
        titleLay->addWidget(m_infoIcon);
    }
    titleLay->addStretch();
    lay->addWidget(titleRow, 1, Qt::AlignVCenter);
}

void SettingCard::setInfoIconColor(const QColor &c)
{
    if (m_infoIcon)
        m_infoIcon->setPixmap(renderInfoIcon(c, devicePixelRatioF()));
}

void SettingCard::setTrailingWidget(QWidget *widget)
{
    if (!widget || m_trailing)
        return;
    m_trailing = widget;
    qobject_cast<QHBoxLayout *>(layout())->addWidget(widget, 0, Qt::AlignVCenter);
}

SettingCardGroup::SettingCardGroup(const QString &title, QWidget *parent)
    : QWidget(parent)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(8);

    auto *titleLabel = new QLabel(title, this);
    titleLabel->setObjectName("settingGroupTitle");
    lay->addWidget(titleLabel);

    m_container = new QFrame(this);
    m_container->setObjectName("settingCardGroup");
    m_cardsLayout = new QVBoxLayout(m_container);
    m_cardsLayout->setContentsMargins(0, 0, 0, 0);
    m_cardsLayout->setSpacing(0);
    lay->addWidget(m_container);
}

void SettingCardGroup::addCard(SettingCard *card)
{
    // 非首卡前插分隔线：1px、左缩进 16 对齐卡片文字起点（Win11 范式）
    if (m_cardCount > 0) {
        auto *sepWrap = new QWidget(m_container);
        sepWrap->setAttribute(Qt::WA_StyledBackground);
        sepWrap->setObjectName("settingCardSeparator");
        sepWrap->setFixedHeight(1);
        auto *sepLay = new QHBoxLayout(sepWrap);
        sepLay->setContentsMargins(16, 0, 0, 0);
        m_cardsLayout->addWidget(sepWrap);
    }
    m_cardsLayout->addWidget(card);
    ++m_cardCount;
}

} // namespace goodybox
