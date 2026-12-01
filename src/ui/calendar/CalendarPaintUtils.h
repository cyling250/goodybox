#pragma once

#include <QColor>
#include <QFont>
#include <QPainterPath>
#include <QRectF>
#include <QString>

#include <algorithm> // std::min

#include "core/calendar/TodoScheduler.h" // TodoVisualState（T-089 三色语义）

namespace goodybox {

// ============================================================
// ui/calendar 模块内共用的绘制小工具（S-03 收敛圆角矩形路径的三份同构副本：
// CalendarRenderer 的匿名 roundedPath / 旧编辑器的 editorRoundPath /
// 已删除的 CalendarRenderer::roundRectPath 死代码，原各持一份逐字相同实现）。
// 跨模块（ui/shared、ui/box）的进一步收敛沿用 box-r1 C-03 登记，不在本批。
// ============================================================

// 圆角矩形路径：radius 超过矩形半边时自动钳制（与原实现逐字等价）
inline QPainterPath roundedPath(const QRectF &r, qreal radius)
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

// ---- 代办三色语义（T-089，2026-11-30 用户裁决：白=等待做 / 绿=做完了 /
// 红=超时了）：桌面格子（CalendarRenderer）与代办面板（CalendarTodoPanel）
// 唯一口径，改色只动这里。深色玻璃底上的取值沿用既有白字基色 ----
inline QColor todoStateColor(TodoVisualState state)
{
    switch (state) {
        case TodoVisualState::Done:
            return QColor(134, 226, 162); // 绿：做完了
        case TodoVisualState::Overdue:
            return QColor(255, 107, 107); // 红：超时了
        case TodoVisualState::Waiting:
            break;
    }
    return QColor(236, 236, 236); // 白：等待做（原格子白字基色）
}

// 日历内容字体（SimSun 优先族：日历/代办域统一口径，逐处 setFamilies 收敛；
// BoxRenderer 的雅黑优先族是有意差异，不收编）
inline QFont calendarContentFont(int pixelSize, bool bold = false)
{
    QFont f;
    f.setFamilies({ QStringLiteral("SimSun"), QStringLiteral("Microsoft YaHei UI") });
    f.setPixelSize(pixelSize);
    f.setBold(bold); // QFont 默认 bold=false，显式 false 与原"不调 setBold"等价
    return f;
}

// QSS 字体族片段（family 列表同上，供样式表拼接处使用；原两处 QSS 只写首选
// 族，引号形态逐字保留）
inline QString calendarContentFontFamilyQss()
{
    return QStringLiteral("'SimSun'");
}

} // namespace goodybox
