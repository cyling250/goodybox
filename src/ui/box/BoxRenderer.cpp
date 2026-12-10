#include "BoxRenderer.h"

#include "core/calendar/CalendarTheme.h" // 2026-12-10 四方向：色相来源=方向主题
#include "ui/theming/FluentTheme.h"     // fluentPaletteDirection（方向缓存口）

#include <QFontMetrics>
#include <QLinearGradient>
#include <QPainter>
#include <QPen>

#include <algorithm>
#include <cmath>

namespace goodybox {

// 记录画布尺寸与 DPR（字号 px 折算、图标缩放、壁纸 provider 同尺寸基准）
BoxRenderer::BoxRenderer(int width, int height, qreal dpr)
    : m_wallpaper(width, height)
    , m_width(width)
    , m_height(height)
    , m_dpr(dpr)
{
}

BoxRenderer::~BoxRenderer() = default;

QPainterPath BoxRenderer::roundedPath(const QRectF &r, qreal radius)
{
    QPainterPath path;
    const qreal d = std::min(radius * 2, std::min(r.width(), r.height()));
    path.moveTo(r.left(), r.top() + d);
    path.arcTo(QRectF(r.left(), r.top(), d, d), 180, -90);
    path.lineTo(r.right() - d, r.top());
    path.arcTo(QRectF(r.right() - d, r.top(), d, d), 90, -90);
    path.lineTo(r.right(), r.bottom() - d);
    path.arcTo(QRectF(r.right() - d, r.bottom() - d, d, d), 0, -90);
    path.lineTo(r.left() + d, r.bottom());
    path.arcTo(QRectF(r.left(), r.bottom() - d, d, d), 270, -90);
    path.closeSubpath();
    return path;
}

QFont BoxRenderer::font(qreal pointSize, bool bold) const
{
    // 与日历同口径：磅值 × 4/3 × DPR 折算成画布物理像素字号。
    // 键折叠：像素字号 + bold×1e6 折进整数键（px 实际 ≤ 数十，无碰撞）
    const int px = qRound(pointSize * 4.0 / 3.0 * m_dpr);
    const int key = px + (bold ? 1000000 : 0);
    const auto it = m_fontCache.constFind(key);
    if (it != m_fontCache.constEnd())
        return it.value();
    QFont f;
    f.setFamilies({ QStringLiteral("Microsoft YaHei UI"), QStringLiteral("SimSun") });
    f.setPixelSize(px);
    f.setBold(bold);
    m_fontCache.insert(key, f);
    return f;
}

const QFontMetrics &BoxRenderer::fontMetricsFor(const QFont &f) const
{
    // 键折叠与 font() 同口径（像素字号 + bold×1e6）
    const int key = f.pixelSize() + (f.bold() ? 1000000 : 0);
    auto it = m_fontMetricsCache.constFind(key);
    if (it == m_fontMetricsCache.constEnd())
        it = m_fontMetricsCache.insert(key, QFontMetrics(f));
    return it.value();
}

// 面板外圈多层圆角描边模拟柔和投影（由外向内、alpha 恒 6 叠深；与日历同一配方）。
// 黑 alpha 投影是贴桌玻璃家族语义色（FluentTheme.h 纪律注已定案豁免，此处注释声明）
void BoxRenderer::drawShadow(QPainter *g, const QRect &panel)
{
    for (int i = 18; i >= 1; i -= 2) {
        QPen pen(QColor(0, 0, 0, 6), 4);
        pen.setJoinStyle(Qt::RoundJoin);
        g->setPen(pen);
        g->setBrush(Qt::NoBrush);
        g->drawPath(roundedPath(QRectF(panel.adjusted(-i, -i, i, i)), 12));
    }
}

// 文字 + (1,1) 偏移黑影双层绘制：壁纸上的可读性兜底（不用 QPaintEffect，成本最低）。
// 黑 alpha 文字影是贴桌玻璃家族语义色（FluentTheme.h 纪律注已定案豁免，此处注释声明）
void BoxRenderer::drawShadowText(QPainter *g, const QString &text, const QFont &f,
                                 const QColor &color, const QPointF &pos)
{
    const QFontMetrics &fm = fontMetricsFor(f); // T-071：缓存替代逐处构造
    g->setFont(f);
    g->setPen(QColor(0, 0, 0, 120));
    g->drawText(QPointF(pos.x() + 1, pos.y() + 1), text);
    g->setPen(color);
    g->drawText(QPointF(pos.x(), pos.y()), text);
}

// 头部按钮矢量图标：‹/› 翻页箭头或 ✛ 十字箭头；enabled=false 降透明度表示不可翻页。
// 明暗两档 alpha 是贴桌玻璃家族的 enabled/disabled 语义（alpha 配方沿用豁免
// 口径）；色相来源 = 方向主题表（2026-12-10 四方向落地，正文/标题同源）
void BoxRenderer::drawHeaderIcon(QPainter *g, BoxHeaderKind kind, const QRect &r, bool enabled,
                                 const QColor &enabledColor, const QColor &disabledColor)
{
    const QColor c = enabled ? enabledColor : disabledColor;
    QPen pen(c, 2);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    g->setPen(pen);
    g->setBrush(Qt::NoBrush);
    const QPointF center = QRectF(r).center();
    if (kind == BoxHeaderKind::Prev || kind == BoxHeaderKind::Next) {
        // 页箭头 ‹ ›
        const qreal dir = kind == BoxHeaderKind::Prev ? -1.0 : 1.0;
        const QPointF tip = center + QPointF(dir * 4.0 * m_dpr, 0);
        g->drawPolyline(QVector<QPointF>{ tip + QPointF(-dir * 5.0 * m_dpr, -5.0 * m_dpr),
                                          tip, tip + QPointF(-dir * 5.0 * m_dpr, 5.0 * m_dpr) });
    } else {
        // 调整：十字箭头（与日历头部 Adjust 同款）
        g->drawLine(QPointF(center.x() - 7 * m_dpr, center.y()),
                    QPointF(center.x() + 7 * m_dpr, center.y()));
        g->drawLine(QPointF(center.x(), center.y() - 7 * m_dpr),
                    QPointF(center.x(), center.y() + 7 * m_dpr));
        g->drawPolyline(QVector<QPointF>{ QPointF(center.x() - 4 * m_dpr, center.y() - 3 * m_dpr),
                                          QPointF(center.x() - 7 * m_dpr, center.y()),
                                          QPointF(center.x() - 4 * m_dpr, center.y() + 3 * m_dpr) });
        g->drawPolyline(QVector<QPointF>{ QPointF(center.x() + 4 * m_dpr, center.y() - 3 * m_dpr),
                                          QPointF(center.x() + 7 * m_dpr, center.y()),
                                          QPointF(center.x() + 4 * m_dpr, center.y() + 3 * m_dpr) });
        g->drawPolyline(QVector<QPointF>{ QPointF(center.x() - 3 * m_dpr, center.y() - 4 * m_dpr),
                                          QPointF(center.x(), center.y() - 7 * m_dpr),
                                          QPointF(center.x() + 3 * m_dpr, center.y() - 4 * m_dpr) });
        g->drawPolyline(QVector<QPointF>{ QPointF(center.x() - 3 * m_dpr, center.y() + 4 * m_dpr),
                                          QPointF(center.x(), center.y() + 7 * m_dpr),
                                          QPointF(center.x() + 3 * m_dpr, center.y() + 4 * m_dpr) });
    }
}

BoxLayout BoxRenderer::render(QPainter *g, const BoxDef &def, const BoxLayout &layout,
                              const QVector<BoxItem> &items, const QPoint &hover, int selected,
                              const QHash<QString, QImage> &icons)
{
    // 布局由面板传入（尺寸纪律统一在 BoxLayout::compute，渲染器只画不布局）
    g->setClipRect(0, 0, m_width, m_height);
    g->setRenderHint(QPainter::Antialiasing);
    g->setRenderHint(QPainter::TextAntialiasing);
    g->setRenderHint(QPainter::SmoothPixmapTransform);
    // 暂存帧私有，可就地整帧清透明（P-062 纪律只约束共享位图：发布仍走
    // commitSurface 原子拷贝）
    g->setCompositionMode(QPainter::CompositionMode_Source);
    g->fillRect(QRect(0, 0, m_width, m_height), Qt::transparent);
    g->setCompositionMode(QPainter::CompositionMode_SourceOver);

    if (def.hidden) {
        // 隐藏盒也要清画布：共享位图是持久的，不清则桌面残留旧帧
        g->setCompositionMode(QPainter::CompositionMode_Source);
        g->fillRect(QRect(0, 0, m_width, m_height), Qt::transparent);
        return layout;
    }

    // 投影 + 玻璃面板（与日历同一配方：壁纸模糊底 + 深色玻璃 + 顶部渐变）。
    // 色相来源 = 方向主题表深色套（本面板恒暗玻璃家族；alpha 配方沿用豁免
    // 口径不变，2026-12-10 四方向落地起 RGB 换主题表）
    const CalendarThemeTokens tok =
        calendarThemeTokens(fluentPaletteDirection(), true);
    drawShadow(g, layout.panel);
    const QPainterPath panelPath = roundedPath(QRectF(layout.panel), 8);
    g->save();
    g->setClipPath(panelPath);
    // 毛玻璃壁纸底（T-060 重写时曾遗漏——纯黑面板+浮空白条即此故）
    const QImage bg = m_wallpaper.blurredWallpaper();
    if (!bg.isNull())
        g->drawImage(0, 0, bg);
    // 深色玻璃底 alpha 语义：贴桌玻璃家族核心配方色，与日历渲染器同一配方
    //（alpha 沿用豁免口径；RGB = 方向主题底板色）
    {
        QColor glass = tok.panelTint;
        glass.setAlpha(190);
        g->fillRect(layout.panel, glass);
    }
    QLinearGradient grad(layout.panel.left(), layout.panel.top(), layout.panel.left(),
                         layout.panel.top() + std::min(180, layout.panel.height()));
    // 顶部渐隐高光黑 alpha：贴桌玻璃家族语义（豁免同上，注释声明）
    grad.setColorAt(0.0, QColor(0, 0, 0, 70));
    grad.setColorAt(1.0, QColor(0, 0, 0, 0));
    g->fillRect(QRectF(layout.panel.left(), layout.panel.top(), layout.panel.width(),
                       std::min(180, layout.panel.height())),
                grad);
    g->restore();

    const float scale = 1.0f; // 字号倍率（无量纲；v1 暂不暴露字号设置）
    const QFont titleFont = font(10.0f * scale, true);
    const QFont labelFont = font(8.4f * scale);
    // 38 逻辑 px → 150% 下 57 物理像素；与 BoxLayout::kCellH=112 的预算注释
    //（10+57+标签）一致
    const int iconSize = qRound(38.0 * m_dpr);

    // 标题（盒名，单行省略）。正文实色取方向主题表 textPrimary（深玻璃底上
    // 的可读层次，恒暗套；alpha 配方沿用豁免口径）
    {
        const QFontMetrics &tfm = fontMetricsFor(titleFont);
        const QString title = tfm.elidedText(
            def.name, Qt::ElideRight, layout.titleRect.width());
        QColor titleColor = tok.textPrimary;
        titleColor.setAlpha(255);
        drawShadowText(g, title, titleFont, titleColor,
                       QPointF(layout.titleRect.left(),
                               layout.titleRect.top()
                                   + (layout.titleRect.height() - tfm.height()) / 2.0));
    }

    // 头部按钮（含悬停底色）
    {
        const int hh = layout.hitHeader(hover);
        const bool canPrev = layout.page > 0;
        const bool canNext = layout.page < layout.pageCount - 1;
        for (int i = 0; i < layout.headerButtons.size(); ++i) {
            const QRect r = layout.headerButtons.at(i);
            if (i == hh) {
                // 白 alpha 命中底：贴桌玻璃家族悬停语义（FluentTheme.h 纪律注
                // 已定案豁免，此处注释声明）
                g->fillPath(roundedPath(QRectF(r.adjusted(-1, -1, 1, 1)), 4),
                            QColor(255, 255, 255, 34));
            }
            const bool enabled = i == int(BoxHeaderKind::Prev) ? canPrev
                               : i == int(BoxHeaderKind::Next) ? canNext
                                                               : true;
            QColor iconEnabled = tok.textPrimary;
            iconEnabled.setAlpha(220);
            QColor iconDisabled = tok.textSecondary;
            iconDisabled.setAlpha(70);
            drawHeaderIcon(g, BoxHeaderKind(i), r, enabled, iconEnabled, iconDisabled);
        }
    }

    // 图标网格（当前页）；可见区间口径 = layout.firstVisibleIndex/visibleCount（勿双写）
    const int first = layout.firstVisibleIndex();
    const int visible = layout.visibleCount(items.size());
    // hover 循环不变，命中下标提出循环免逐格重算（纯循环不变量外提）
    const int hoveredCell = layout.hitCell(hover);
    for (int i = 0; i < visible; ++i) {
        const QRect cell = layout.cells.at(i);
        const int idx = first + i;
        const bool hovered = hoveredCell == i;
        const bool isSelected = idx == selected;
        if (hovered || isSelected) {
            const QRect bg = cell.adjusted(3, 3, -3, -3);
            // 悬停/选中底 = 方向 accent（色卡 mock 口径：悬停条目亮 accent 底）；
            // 选中比悬停深一档，同格同时选中+悬停取选中。alpha 沿用玻璃家族
            // 半透配方（原白 alpha 两档的 accent 化替换）；accentBar 取 RGB
            // 后重设 alpha（其自带 235 是周数条语义，格底用悬停/选中两档）
            QColor fill = tok.accentBar;
            fill.setAlpha(isSelected ? 190 : 140);
            g->fillPath(roundedPath(QRectF(bg), 6), fill);
        }
        // 图标（缓存未命中画首字符占位块，后台提取完成后面板会再渲染）
        const BoxItem &e = items.at(idx);
        const QImage icon = icons.value(e.target);
        const QRect iconRect(cell.left() + (cell.width() - iconSize) / 2,
                             cell.top() + 10, iconSize, iconSize);
        if (!icon.isNull()) {
            g->drawImage(iconRect, icon);
        } else {
            const QRect ph = iconRect.adjusted(4, 4, -4, -4);
            // 占位块白 alpha 底（玻璃家族配方豁免不变）+ 主题色首字
            g->fillPath(roundedPath(QRectF(ph), 6), QColor(255, 255, 255, 22));
            QColor phColor = tok.textPrimary;
            phColor.setAlpha(200);
            g->setPen(phColor);
            g->setFont(labelFont);
            const QString initial = e.name.left(1).toUpper();
            g->drawText(QRectF(ph), Qt::AlignCenter, initial);
        }
        // 标签（单行省略，阴影字）。基线 = 图标底 + 间距 + ascent（T-061：旧式
        // “iconSize+14” 漏了图标顶偏移与 ascent，文字顶叠进图标底缘）；
        // 极端 DPI 兜底：文字底（含 descent）不许压出格子。
        // 色相来源 = 方向主题表；悬停/选中格压 accent 底时文字翻底板深色
        //（色卡 mock 口径：accent 实底上用面板深字保对比）
        const QFontMetrics &lfm = fontMetricsFor(labelFont);
        const QString label = lfm.elidedText(e.name, Qt::ElideRight, cell.width() - 10);
        const qreal lw = lfm.horizontalAdvance(label);
        const qreal baseline =
            std::min(qreal(iconRect.bottom() + 1 + qRound(7.0 * m_dpr) + lfm.ascent()),
                     qreal(cell.bottom()) - lfm.descent() - 2.0);
        QColor labelColor;
        if (hovered || isSelected) {
            labelColor = tok.panelSolid;
        } else {
            labelColor = tok.textPrimary;
            labelColor.setAlpha(225);
        }
        drawShadowText(g, label, labelFont, labelColor,
                       QPointF(cell.left() + (cell.width() - lw) / 2.0, baseline));
    }

    // 空盒提示。次级文本取方向主题表 textSecondary（alpha 配方沿用豁免口径）
    if (items.isEmpty()) {
        QFont hintFont = font(8.6f * scale);
        g->setFont(hintFont);
        QColor hintColor = tok.textSecondary;
        hintColor.setAlpha(190);
        g->setPen(hintColor);
        const int hintY = layout.headerBar.bottom() + 1
                          + (layout.rows * BoxLayout::kCellH) / 2;
        g->drawText(QRectF(layout.panel.left(), hintY - 20, layout.panel.width(), 40),
                    Qt::AlignHCenter | Qt::AlignVCenter,
                    // T-062 修复: 空盒提示原指向 T-059 已移除的"⚙ 打开所在文件夹"
                    // 入口（现盒头中键是 ✛ 调整），改为指向管理器的真实路径（BUG-05）；
                    // T-069b 后管理器唯一入口在设置页，提示同步改指向
                    QStringLiteral("把文件放进绑定的文件夹\n（设置 → 收纳盒管理 → 打开文件夹）"));
    }

    // 页指示：≤9 页画圆点，否则「n/m」文本。当前页 = 方向 accent，他页 =
    // 主题正文淡档（原白 alpha 两档页指示语义的方向化替换，alpha 配方不变）
    if (layout.pageCount > 1) {
        if (!layout.dots.isEmpty()) {
            for (int i = 0; i < layout.dots.size(); ++i) {
                QColor c;
                if (i == layout.page) {
                    c = tok.accentBar;
                } else {
                    c = tok.textPrimary;
                    c.setAlpha(70);
                }
                g->fillPath(roundedPath(QRectF(layout.dots.at(i)), 4), c);
            }
        } else {
            QFont pageFont = font(8.0f * scale);
            const QString text =
                QStringLiteral("%1/%2").arg(layout.page + 1).arg(layout.pageCount);
            g->setFont(pageFont);
            QColor pageColor = tok.textPrimary;
            pageColor.setAlpha(160);
            g->setPen(pageColor);
            g->drawText(QRectF(layout.panel.left(), layout.panel.bottom() + 1
                                                     - BoxLayout::kDotsHeight,
                               layout.panel.width(), BoxLayout::kDotsHeight),
                        Qt::AlignHCenter | Qt::AlignVCenter, text);
        }
    }

    return layout;
}

} // namespace goodybox
