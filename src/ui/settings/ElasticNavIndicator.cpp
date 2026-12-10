#include "ElasticNavIndicator.h"

#include "ui/ThemeColors.h"
#include "ui/theming/FluentTheme.h"

#include <QGuiApplication>
#include <QListWidget>
#include <QPainter>
#include <QScrollBar>
#include <QTimer>

namespace goodybox {

namespace {

// elastic-tab-indicator v2 参数（网页侧同源，两处同步改）
constexpr double kLeadStiffness = 300.0;
constexpr double kLeadDamping = 20.0;
constexpr double kTrailStiffness = 90.0;
constexpr double kTrailDamping = 17.0;
constexpr double kSubstepSec = 1.0 / 240.0; // 半隐式欧拉子步（网页口径）
constexpr int kFrameMs = 16;                // 帧节拍（~60fps）
constexpr int kBarWidth = 3;                // 条宽（网页 .eti-bar 同款 3px）

// 豁免留痕：原生弹簧参数（前沿 300/20、后沿 90/17，~850ms 收敛）与网页侧
//（gah/web/index.html 头部豁免留痕）同源，系有意物理签名交互，属八项原则②
//「过渡 ≤300ms」预算的显式豁免——后续审阅勿改（两侧参数仍需同步改）。

} // namespace

ElasticNavIndicator::ElasticNavIndicator(QListWidget *nav)
    : QWidget(nav)
    , m_nav(nav)
{
    setObjectName("elasticNavIndicator");
    // 覆盖层：不吃鼠标事件；无系统底色，内容由 paintEvent 全权绘制
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setFixedWidth(kBarWidth);
    setVisible(false); // 首次 followRow 后显示（无行时保持隐藏）

    m_timer = new QTimer(this);
    m_timer->setInterval(kFrameMs);
    connect(m_timer, &QTimer::timeout, this, &ElasticNavIndicator::tick);
    // 主题明暗切换跟随：accent 缓存刷新 + 重绘（token 不再每帧重建整套）
    refreshAccent();
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
            this, [this]() {
                refreshAccent();
                update();
            });
    // 预防性接线：导航当前固定不滚（8 个固定分类「永不需滚」，见
    // SettingsDialog），一旦加项出滚，visualItemRect 随视口平移——滚动即
    // 重测，指示条不错位（this/nav/滚动条同树，随析构自动断连）
    connect(m_nav->verticalScrollBar(), &QScrollBar::valueChanged,
            this, &ElasticNavIndicator::remeasure);
}

void ElasticNavIndicator::refreshAccent()
{
    m_accent = QColor(QString::fromLatin1(fluentTheme(uiColorSchemeDark()).accent));
}

QRect ElasticNavIndicator::rowBarRect(int row) const
{
    const QListWidgetItem *it = m_nav->item(row);
    if (!it)
        return {};
    const QRect r = m_nav->visualItemRect(it);
    // 条贴行左缘，上下各收 7px（行高 ~34px → 条高 ~20px，视觉对齐文字块）
    return {r.left() + 2, r.top() + 7, kBarWidth, qMax(6, r.height() - 14)};
}

void ElasticNavIndicator::followRow(int row)
{
    const QRect target = rowBarRect(row);
    if (target.isNull())
        return;
    m_targetTop = target.top();
    m_targetBottom = target.bottom();
    m_barLeft = target.left(); // 恒定 x 顺路入缓存（tick 不再每帧 rowBarRect）
    if (m_row < 0 || !fluent::clientAreaAnimationEnabled()) {
        // 首定位 / 减少动态：直接落位（质量要求：跳过弹簧直接到终态）。
        // 探测收编 fluent:: 单一出处（T-120 批二，原自家 SPI 副本退役——
        // P-091 先例同款解法，不再各自为政）
        m_top = m_targetTop;
        m_bottom = m_targetBottom;
        m_velTop = m_velBottom = 0;
        m_row = row;
        setGeometry(m_barLeft, qRound(m_top), kBarWidth, qRound(m_bottom - m_top));
        setVisible(true);
        raise();
        update();
        m_timer->stop();
        return;
    }
    m_row = row;
    setVisible(true);
    raise();
    if (!m_timer->isActive())
        m_timer->start();
    tick(); // 立即出首帧（行高切换无 16ms 空窗）
}

void ElasticNavIndicator::remeasure()
{
    if (m_row >= 0)
        followRow(m_row);
}

void ElasticNavIndicator::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    remeasure(); // 对话框首绘/尺寸变化后重测（visualItemRect 才有效）
}

void ElasticNavIndicator::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    // accent 走构造/colorSchemeChanged 缓存（Fluent 纪律：不写十六进制字面量）
    p.setBrush(m_accent);
    p.drawRoundedRect(rect(), 2, 2);
}

void ElasticNavIndicator::tick()
{
    // 移动方向前沿 = 目标侧那一条：硬弹簧先行过冲，软弹簧慢半拍收拢
    const bool movingDown = (m_targetTop + m_targetBottom) / 2 >= (m_top + m_bottom) / 2;
    const double kTop = movingDown ? kTrailStiffness : kLeadStiffness;
    const double dTop = movingDown ? kTrailDamping : kLeadDamping;
    const double kBottom = movingDown ? kLeadStiffness : kTrailStiffness;
    const double dBottom = movingDown ? kLeadDamping : kTrailDamping;

    // 一帧 ≈ 16ms：按 1/240s 子步积分（与网页采样口径一致）
    const int substeps = qMax(1, qRound(kFrameMs / 1000.0 / kSubstepSec));
    for (int i = 0; i < substeps; ++i) {
        const double aTop = -kTop * (m_top - m_targetTop) - dTop * m_velTop;
        m_velTop += aTop * kSubstepSec;
        m_top += m_velTop * kSubstepSec;
        const double aBottom = -kBottom * (m_bottom - m_targetBottom) - dBottom * m_velBottom;
        m_velBottom += aBottom * kSubstepSec;
        m_bottom += m_velBottom * kSubstepSec;
    }

    // 收敛判据：两沿都贴近目标且近静止 → 停表落位（连点中途不重置，
    // 下一帧继承实时位置与速度）
    const bool settled = qAbs(m_top - m_targetTop) < 0.5 && qAbs(m_bottom - m_targetBottom) < 0.5
                         && qAbs(m_velTop) < 4.0 && qAbs(m_velBottom) < 4.0;
    if (settled) {
        m_top = m_targetTop;
        m_bottom = m_targetBottom;
        m_velTop = m_velBottom = 0;
        m_timer->stop();
    }
    setGeometry(m_barLeft, qRound(m_top), kBarWidth,
                qMax(3, qRound(m_bottom - m_top)));
    update();
}

} // namespace goodybox
