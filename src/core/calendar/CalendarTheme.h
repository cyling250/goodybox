#pragma once

#include <QColor>
#include <QString>
#include <QStringList>

namespace goodybox {

// ============================================================
// 桌面日历外观主题（T-103）：四套预设配色 token，渲染器唯一消费口。
// 数据层（core）不放 UI——domain_tests 直测 token 表与回退语义。
// 每套 token 含：玻璃底板色（RGB + 基准 alpha，透明度设置按百分比缩放）、
// 关玻璃实底色、文字三级、节气/链接/暖强调、网格线、引导气泡、
// 代办等待色（浅色主题下白色等待字不可读，按主题给出深字）。
// ============================================================
struct CalendarThemeTokens
{
    QString id;           // ink / obsidian / cloud / sand
    QString title;        // 展示名（设置页下拉）
    QColor panelTint;     // 玻璃底板色（RGB；alpha 取 panelTintBaseAlpha）
    int panelTintBaseAlpha = 182; // opacity=100% 时的底板 alpha 基准
    QColor panelSolid;    // 关玻璃（毛玻璃特效关）时的实底色（RGB）
    QColor textPrimary;   // 日期数字 / 标题 / 星期表头
    QColor textSecondary; // 农历平字 / 周数 / 省略号
    QColor textWeekHeader; // 星期表头（可与 textPrimary 同值）
    QColor solarTerm;     // 节气绿
    QColor link;          // 月工作摘要链接
    QColor linkHover;     // 链接悬停
    QColor accentWarm;    // 节日 / 「有记录」暖强调
    QColor accentBar;     // 当前周金色条
    QColor gridLine;      // 网格线
    QColor pillBg;        // 引导气泡底
    QColor pillBorder;    // 引导气泡描边
    QColor pillText;      // 引导气泡文字
    QColor todoWaiting;   // 代办「等待」态文字（白/绿/红三色中随主题的一项）
};

// 全部主题 id（设置页下拉与测试锚点）；顺序即展示顺序
QStringList calendarThemeIds();

// 主题展示名
QString calendarThemeTitle(const QString &id);

// id → token 表；未知 id（旧档手改 JSON/损坏）回退 ink
CalendarThemeTokens calendarThemeTokens(const QString &id);

} // namespace goodybox
