#pragma once

#include <QColor>
#include <QString>
#include <QStringList>

namespace goodybox {

// ============================================================
// 桌面日历外观主题（T-103；2026-12-10 四方向重做，旧 ink/cloud/sand 退役）：
// 四套方向配色 token，渲染器唯一消费口。数据层（core）不放 UI——
// domain_tests 直测 token 表与回退语义。
// 方向只决定色系，明暗由调用方传入（桌面玻璃与 Fluent 菜单层同随系统
// uiColorSchemeDark()；单参重载为便利口，内部按系统色 scheme 解析）。
// 每套 token 含：玻璃底板色（RGB + 基准 alpha，透明度设置按百分比缩放）、
// 关玻璃实底色、文字三级、节气/链接/暖强调、当前周强调条、网格线、
// 引导气泡、周末列（日期字 + 列色染）、代办三态色（等待/完成/超时随主题）。
// ============================================================
struct CalendarThemeTokens
{
    QString id;           // paper / pine / gilt / dusk
    QString title;        // 展示名（设置页下拉）
    QColor panelTint;     // 玻璃底板色（RGB；alpha 取 panelTintBaseAlpha）
    int panelTintBaseAlpha = 182; // opacity=100% 时的底板 alpha 基准
    QColor panelSolid;    // 关玻璃（毛玻璃特效关）时的实底色（RGB）
    QColor textPrimary;   // 日期数字 / 标题
    QColor textSecondary; // 农历平字 / 周数 / 省略号
    QColor textWeekHeader; // 星期表头（周一~周五列）
    QColor solarTerm;     // 节气绿（语义固定绿系，随方向调明度）
    QColor link;          // 月工作摘要链接
    QColor linkHover;     // 链接悬停
    QColor accentWarm;    // 节日 / 「有记录」暖强调
    QColor accentBar;     // 当前周强调条（随方向 accent 化）
    QColor weekendDate;   // 周末列日期字（节日红族，中文日历惯例）
    QColor weekendTint;   // 周末列底色染（低 alpha）
    QColor gridLine;      // 网格线
    QColor pillBg;        // 引导气泡底
    QColor pillBorder;    // 引导气泡描边
    QColor pillText;      // 引导气泡文字
    QColor todoWaiting;   // 代办「等待」态文字
    QColor todoDone;      // 代办「完成」态文字（绿系）
    QColor todoOver;      // 代办「超时」态文字（红族）
};

// 全部方向 id（设置页下拉与测试锚点）；顺序即展示顺序
QStringList calendarThemeIds();

// 方向展示名
QString calendarThemeTitle(const QString &id);

// id → token 表（dark 显式传入）；未知 id（旧档保存的 ink/cloud/sand/obsidian
// 或手改 JSON 损坏）回退默认方向 paper
CalendarThemeTokens calendarThemeTokens(const QString &id, bool dark);

// 便利重载：按系统色 scheme 解析明暗（无 QGuiApplication 实例时按浅色）
CalendarThemeTokens calendarThemeTokens(const QString &id);

} // namespace goodybox
