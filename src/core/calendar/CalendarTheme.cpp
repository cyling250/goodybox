#include "CalendarTheme.h"

namespace goodybox {

namespace {

// 墨玉（默认 = 历史观感）：深蓝黑玻璃，白字绿农历
CalendarThemeTokens inkTheme()
{
    CalendarThemeTokens t;
    t.id = QStringLiteral("ink");
    t.title = QStringLiteral("墨玉");
    t.panelTint = QColor(6, 6, 14);
    t.panelTintBaseAlpha = 182;
    t.panelSolid = QColor(22, 24, 32);
    t.textPrimary = QColor(246, 246, 246);
    t.textSecondary = QColor(188, 188, 188);
    t.textWeekHeader = QColor(226, 226, 226);
    t.solarTerm = QColor(112, 214, 138);
    t.link = QColor(158, 210, 255, 225);
    t.linkHover = QColor(120, 200, 255, 255);
    t.accentWarm = QColor(240, 166, 72); // overlay::warmAccent() 同值（避免 UI 依赖）
    t.accentBar = QColor(240, 150, 40, 235);
    t.gridLine = QColor(255, 255, 255, 30);
    t.pillBg = QColor(18, 20, 26, 225);
    t.pillBorder = QColor(255, 255, 255, 52);
    t.pillText = QColor(240, 240, 240);
    t.todoWaiting = QColor(246, 246, 246);
    return t;
}

// 曜石：纯黑调、无蓝底、对比更强
CalendarThemeTokens obsidianTheme()
{
    CalendarThemeTokens t;
    t.id = QStringLiteral("obsidian");
    t.title = QStringLiteral("曜石");
    t.panelTint = QColor(8, 8, 10);
    t.panelTintBaseAlpha = 196;
    t.panelSolid = QColor(14, 14, 16);
    t.textPrimary = QColor(240, 240, 240);
    t.textSecondary = QColor(160, 160, 165);
    t.textWeekHeader = QColor(208, 208, 212);
    t.solarTerm = QColor(122, 220, 142);
    t.link = QColor(172, 208, 255, 225);
    t.linkHover = QColor(130, 196, 255, 255);
    t.accentWarm = QColor(255, 176, 32);
    t.accentBar = QColor(236, 148, 42, 235);
    t.gridLine = QColor(255, 255, 255, 24);
    t.pillBg = QColor(12, 12, 14, 232);
    t.pillBorder = QColor(255, 255, 255, 44);
    t.pillText = QColor(236, 236, 238);
    t.todoWaiting = QColor(240, 240, 240);
    return t;
}

// 云白：浅色纸感底 + 深灰字（亮壁纸搭配；文字不透明白改深灰保对比）
CalendarThemeTokens cloudTheme()
{
    CalendarThemeTokens t;
    t.id = QStringLiteral("cloud");
    t.title = QStringLiteral("云白");
    t.panelTint = QColor(246, 244, 238);
    t.panelTintBaseAlpha = 214;
    t.panelSolid = QColor(246, 244, 238);
    t.textPrimary = QColor(42, 44, 51);
    t.textSecondary = QColor(107, 110, 118);
    t.textWeekHeader = QColor(58, 61, 68);
    t.solarTerm = QColor(38, 132, 74);
    t.link = QColor(27, 109, 193, 235);
    t.linkHover = QColor(62, 134, 216, 255);
    t.accentWarm = QColor(200, 118, 10);
    t.accentBar = QColor(226, 148, 38, 235);
    t.gridLine = QColor(0, 0, 0, 26);
    t.pillBg = QColor(255, 255, 255, 232);
    t.pillBorder = QColor(0, 0, 0, 42);
    t.pillText = QColor(52, 55, 62);
    t.todoWaiting = QColor(74, 77, 85);
    return t;
}

// 暖沙：暖棕调底 + 米白字（搭暖色壁纸）
CalendarThemeTokens sandTheme()
{
    CalendarThemeTokens t;
    t.id = QStringLiteral("sand");
    t.title = QStringLiteral("暖沙");
    t.panelTint = QColor(58, 47, 38);
    t.panelTintBaseAlpha = 205;
    t.panelSolid = QColor(64, 52, 42);
    t.textPrimary = QColor(243, 234, 224);
    t.textSecondary = QColor(201, 188, 169);
    t.textWeekHeader = QColor(226, 213, 196);
    t.solarTerm = QColor(156, 207, 143);
    t.link = QColor(255, 205, 138, 230);
    t.linkHover = QColor(255, 216, 158, 255);
    t.accentWarm = QColor(255, 186, 96);
    t.accentBar = QColor(244, 160, 60, 235);
    t.gridLine = QColor(255, 235, 200, 30);
    t.pillBg = QColor(46, 37, 30, 230);
    t.pillBorder = QColor(255, 235, 200, 56);
    t.pillText = QColor(243, 234, 224);
    t.todoWaiting = QColor(243, 234, 224);
    return t;
}

} // namespace

QStringList calendarThemeIds()
{
    return {QStringLiteral("ink"), QStringLiteral("obsidian"),
            QStringLiteral("cloud"), QStringLiteral("sand")};
}

QString calendarThemeTitle(const QString &id)
{
    return calendarThemeTokens(id).title;
}

CalendarThemeTokens calendarThemeTokens(const QString &id)
{
    if (id == QLatin1String("obsidian"))
        return obsidianTheme();
    if (id == QLatin1String("cloud"))
        return cloudTheme();
    if (id == QLatin1String("sand"))
        return sandTheme();
    return inkTheme(); // 默认（含未知 id 回退）
}

} // namespace goodybox
