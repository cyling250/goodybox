#include "CalendarTheme.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QStyleHints>

namespace goodybox {

namespace {

// ============================================================
// 四方向主题表（2026-12-10 色卡评选落地，色值真源 = 原型/色卡/ 与
// requirements/20261210-palette-four-directions.md；全部文字对已过
// WCAG AA，验证脚本 temp_scripts/script_20261210_215500_palette_contrast.py）
// 每方向浅/深两套：桌面玻璃明暗随系统 uiColorSchemeDark()，与 Fluent 菜单层
// 同步切换。方向 = 色系，明暗 = 模式。
// ============================================================

// 宣纸墨朱（默认方向）：纸墨为底、朱砂为印——浅色如晨读，深色如灯下夜读
CalendarThemeTokens paperTheme(bool dark)
{
    CalendarThemeTokens t;
    t.id = QStringLiteral("paper");
    t.title = QStringLiteral("宣纸墨朱");
    if (dark) {
        t.panelTint = QColor(0x1D, 0x1A, 0x15);
        t.panelTintBaseAlpha = 182;
        t.panelSolid = QColor(0x1D, 0x1A, 0x15);
        t.textPrimary = QColor(0xED, 0xE6, 0xD8);
        t.textSecondary = QColor(0x9A, 0x91, 0x7E);
        t.textWeekHeader = QColor(0xC4, 0xBA, 0xA6);
        t.solarTerm = QColor(0x8F, 0xB0, 0x7A);
        t.link = QColor(0xD0, 0x76, 0x4F, 225);
        t.linkHover = QColor(0xE0, 0x8B, 0x67, 255);
        t.accentWarm = QColor(0xD0, 0x76, 0x4F);
        t.accentBar = QColor(0xD0, 0x76, 0x4F, 235);
        t.weekendDate = QColor(0xD0, 0x76, 0x4F);
        t.weekendTint = QColor(0xD0, 0x76, 0x4F, 22);
        t.gridLine = QColor(255, 255, 255, 32);
        t.pillBg = QColor(0x2A, 0x26, 0x20, 232);
        t.pillBorder = QColor(0xED, 0xE6, 0xD8, 52);
        t.pillText = QColor(0xED, 0xE6, 0xD8);
        t.todoWaiting = QColor(0xE4, 0xDC, 0xCC);
        t.todoDone = QColor(0x7F, 0xB6, 0x85);
        t.todoOver = QColor(0xE0, 0x7B, 0x68);
    } else {
        t.panelTint = QColor(0xF5, 0xF1, 0xE8);
        t.panelTintBaseAlpha = 214;
        t.panelSolid = QColor(0xF5, 0xF1, 0xE8);
        t.textPrimary = QColor(0x26, 0x22, 0x1B);
        t.textSecondary = QColor(0x6E, 0x67, 0x59);
        t.textWeekHeader = QColor(0x3F, 0x3A, 0x31);
        t.solarTerm = QColor(0x54, 0x70, 0x3F);
        t.link = QColor(0xA6, 0x3D, 0x2B, 230);
        t.linkHover = QColor(0x8F, 0x33, 0x1F, 255);
        t.accentWarm = QColor(0xB0, 0x43, 0x2C);
        t.accentBar = QColor(0xA6, 0x3D, 0x2B, 235);
        t.weekendDate = QColor(0xB0, 0x43, 0x2C);
        t.weekendTint = QColor(0xB0, 0x43, 0x2C, 16);
        t.gridLine = QColor(0x26, 0x22, 0x1B, 30);
        t.pillBg = QColor(0xFB, 0xF9, 0xF4, 232);
        t.pillBorder = QColor(0x26, 0x22, 0x1B, 42);
        t.pillText = QColor(0x26, 0x22, 0x1B);
        t.todoWaiting = QColor(0x3A, 0x35, 0x2C);
        t.todoDone = QColor(0x44, 0x75, 0x3F);
        t.todoOver = QColor(0xA6, 0x3D, 0x2B);
    }
    return t;
}

// 松烟青瓷：松烟墨与青瓷釉（id 沿用旧 pine，承接老松烟用户；取值即
// 色卡 B「松烟青瓷」，为旧 everforest 松烟的正统进化）
CalendarThemeTokens pineTheme(bool dark)
{
    CalendarThemeTokens t;
    t.id = QStringLiteral("pine");
    t.title = QStringLiteral("松烟青瓷");
    if (dark) {
        t.panelTint = QColor(0x17, 0x1D, 0x1A);
        t.panelTintBaseAlpha = 200;
        t.panelSolid = QColor(0x17, 0x1D, 0x1A);
        t.textPrimary = QColor(0xE6, 0xED, 0xE8);
        t.textSecondary = QColor(0x8F, 0xA0, 0x96);
        t.textWeekHeader = QColor(0xBE, 0xCB, 0xC3);
        t.solarTerm = QColor(0x6F, 0xAE, 0x8F);
        t.link = QColor(0x7F, 0xB9, 0xA2, 230);
        t.linkHover = QColor(0x93, 0xC7, 0xB2, 255);
        t.accentWarm = QColor(0xC9, 0x7A, 0x72);
        t.accentBar = QColor(0x7F, 0xB9, 0xA2, 235);
        t.weekendDate = QColor(0xC9, 0x7A, 0x72);
        t.weekendTint = QColor(0xC9, 0x7A, 0x72, 22);
        t.gridLine = QColor(0xE6, 0xED, 0xE8, 30);
        t.pillBg = QColor(0x26, 0x2D, 0x29, 232);
        t.pillBorder = QColor(0xE6, 0xED, 0xE8, 48);
        t.pillText = QColor(0xE6, 0xED, 0xE8);
        t.todoWaiting = QColor(0xDC, 0xE4, 0xDF);
        t.todoDone = QColor(0x6F, 0xBF, 0x9A);
        t.todoOver = QColor(0xD9, 0x77, 0x68);
    } else {
        t.panelTint = QColor(0xF2, 0xF5, 0xF3);
        t.panelTintBaseAlpha = 214;
        t.panelSolid = QColor(0xF2, 0xF5, 0xF3);
        t.textPrimary = QColor(0x1E, 0x26, 0x22);
        t.textSecondary = QColor(0x63, 0x73, 0x6A);
        t.textWeekHeader = QColor(0x3D, 0x4A, 0x43);
        t.solarTerm = QColor(0x43, 0x6E, 0x58);
        t.link = QColor(0x2E, 0x6B, 0x52, 230);
        t.linkHover = QColor(0x24, 0x56, 0x41, 255);
        t.accentWarm = QColor(0xA5, 0x4D, 0x48);
        t.accentBar = QColor(0x2E, 0x6B, 0x52, 235);
        t.weekendDate = QColor(0xA5, 0x4D, 0x48);
        t.weekendTint = QColor(0xA5, 0x4D, 0x48, 16);
        t.gridLine = QColor(0x1E, 0x26, 0x22, 30);
        t.pillBg = QColor(0xF8, 0xFA, 0xF8, 232);
        t.pillBorder = QColor(0x1E, 0x26, 0x22, 42);
        t.pillText = QColor(0x1E, 0x26, 0x22);
        t.todoWaiting = QColor(0x2A, 0x33, 0x2E);
        t.todoDone = QColor(0x2F, 0x72, 0x56);
        t.todoOver = QColor(0xA5, 0x4D, 0x48);
    }
    return t;
}

// 黛夜鎏金：黛蓝夜空、鎏金点睛——深色模式金作主强调（现网「当前周金条」
// 的直系进化），浅色退为黛蓝冷静版
CalendarThemeTokens giltTheme(bool dark)
{
    CalendarThemeTokens t;
    t.id = QStringLiteral("gilt");
    t.title = QStringLiteral("黛夜鎏金");
    if (dark) {
        t.panelTint = QColor(0x0F, 0x14, 0x1C);
        t.panelTintBaseAlpha = 182;
        t.panelSolid = QColor(0x0F, 0x14, 0x1C);
        t.textPrimary = QColor(0xE7, 0xEC, 0xF4);
        t.textSecondary = QColor(0x88, 0x94, 0xA6);
        t.textWeekHeader = QColor(0xB6, 0xC2, 0xD4);
        t.solarTerm = QColor(0x6F, 0xA3, 0xB5);
        t.link = QColor(0xD9, 0xB4, 0x5C, 225);
        t.linkHover = QColor(0xE4, 0xC4, 0x7C, 255);
        t.accentWarm = QColor(0xD9, 0x7A, 0x62);
        t.accentBar = QColor(0xD9, 0xB4, 0x5C, 235);
        t.weekendDate = QColor(0xD9, 0x7A, 0x62);
        t.weekendTint = QColor(0xD9, 0x7A, 0x62, 22);
        t.gridLine = QColor(0xE7, 0xEC, 0xF4, 30);
        t.pillBg = QColor(0x1C, 0x24, 0x30, 232);
        t.pillBorder = QColor(0xE7, 0xEC, 0xF4, 48);
        t.pillText = QColor(0xE7, 0xEC, 0xF4);
        t.todoWaiting = QColor(0xDC, 0xE3, 0xEC);
        t.todoDone = QColor(0x63, 0xB8, 0xA5);
        t.todoOver = QColor(0xE0, 0x82, 0x68);
    } else {
        t.panelTint = QColor(0xF1, 0xF3, 0xF6);
        t.panelTintBaseAlpha = 214;
        t.panelSolid = QColor(0xF1, 0xF3, 0xF6);
        t.textPrimary = QColor(0x1A, 0x22, 0x30);
        t.textSecondary = QColor(0x64, 0x70, 0x7F);
        t.textWeekHeader = QColor(0x3B, 0x48, 0x5A);
        t.solarTerm = QColor(0x3D, 0x6B, 0x80);
        t.link = QColor(0x2B, 0x53, 0x78, 230);
        t.linkHover = QColor(0x1F, 0x42, 0x60, 255);
        t.accentWarm = QColor(0xA8, 0x4A, 0x3C);
        t.accentBar = QColor(0x2B, 0x53, 0x78, 235);
        t.weekendDate = QColor(0xA8, 0x4A, 0x3C);
        t.weekendTint = QColor(0xA8, 0x4A, 0x3C, 16);
        t.gridLine = QColor(0x1A, 0x22, 0x30, 30);
        t.pillBg = QColor(0xF9, 0xFA, 0xFB, 232);
        t.pillBorder = QColor(0x1A, 0x22, 0x30, 42);
        t.pillText = QColor(0x1A, 0x22, 0x30);
        t.todoWaiting = QColor(0x23, 0x2C, 0x3A);
        t.todoDone = QColor(0x32, 0x7A, 0x6C);
        t.todoOver = QColor(0xA8, 0x4A, 0x3C);
    }
    return t;
}

// 暮山紫：「烟光凝而暮山紫」——全套唯一紫调，银灰纸底一点暮紫
CalendarThemeTokens duskTheme(bool dark)
{
    CalendarThemeTokens t;
    t.id = QStringLiteral("dusk");
    t.title = QStringLiteral("暮山紫");
    if (dark) {
        t.panelTint = QColor(0x16, 0x13, 0x20);
        t.panelTintBaseAlpha = 182;
        t.panelSolid = QColor(0x16, 0x13, 0x20);
        t.textPrimary = QColor(0xEA, 0xE7, 0xF0);
        t.textSecondary = QColor(0x92, 0x8D, 0xA1);
        t.textWeekHeader = QColor(0xC0, 0xBA, 0xCC);
        t.solarTerm = QColor(0x86, 0xAC, 0x8F);
        t.link = QColor(0xB2, 0x95, 0xCE, 230);
        t.linkHover = QColor(0xC2, 0xA9, 0xD9, 255);
        t.accentWarm = QColor(0xD3, 0x79, 0x8B);
        t.accentBar = QColor(0xB2, 0x95, 0xCE, 235);
        t.weekendDate = QColor(0xD3, 0x79, 0x8B);
        t.weekendTint = QColor(0xD3, 0x79, 0x8B, 22);
        t.gridLine = QColor(0xEA, 0xE7, 0xF0, 30);
        t.pillBg = QColor(0x24, 0x21, 0x30, 232);
        t.pillBorder = QColor(0xEA, 0xE7, 0xF0, 48);
        t.pillText = QColor(0xEA, 0xE7, 0xF0);
        t.todoWaiting = QColor(0xDC, 0xDA, 0xE4);
        t.todoDone = QColor(0x6F, 0xAF, 0x85);
        t.todoOver = QColor(0xDD, 0x7E, 0x8E);
    } else {
        t.panelTint = QColor(0xF1, 0xF0, 0xF4);
        t.panelTintBaseAlpha = 214;
        t.panelSolid = QColor(0xF1, 0xF0, 0xF4);
        t.textPrimary = QColor(0x21, 0x1E, 0x28);
        t.textSecondary = QColor(0x67, 0x64, 0x74);
        t.textWeekHeader = QColor(0x41, 0x3E, 0x4D);
        t.solarTerm = QColor(0x56, 0x74, 0x5C);
        t.link = QColor(0x6E, 0x55, 0x88, 230);
        t.linkHover = QColor(0x58, 0x44, 0x6F, 255);
        t.accentWarm = QColor(0xA0, 0x3A, 0x4E);
        t.accentBar = QColor(0x6E, 0x55, 0x88, 235);
        t.weekendDate = QColor(0xA0, 0x3A, 0x4E);
        t.weekendTint = QColor(0xA0, 0x3A, 0x4E, 16);
        t.gridLine = QColor(0x21, 0x1E, 0x28, 30);
        t.pillBg = QColor(0xF9, 0xF8, 0xFA, 232);
        t.pillBorder = QColor(0x21, 0x1E, 0x28, 42);
        t.pillText = QColor(0x21, 0x1E, 0x28);
        t.todoWaiting = QColor(0x2C, 0x29, 0x35);
        t.todoDone = QColor(0x3E, 0x73, 0x51);
        t.todoOver = QColor(0xA0, 0x3A, 0x4E);
    }
    return t;
}

} // namespace

QStringList calendarThemeIds()
{
    return {QStringLiteral("paper"), QStringLiteral("pine"),
            QStringLiteral("gilt"), QStringLiteral("dusk")};
}

QString calendarThemeTitle(const QString &id)
{
    return calendarThemeTokens(id).title;
}

CalendarThemeTokens calendarThemeTokens(const QString &id, bool dark)
{
    if (id == QLatin1String("pine"))
        return pineTheme(dark);
    if (id == QLatin1String("gilt"))
        return giltTheme(dark);
    if (id == QLatin1String("dusk"))
        return duskTheme(dark);
    return paperTheme(dark); // 默认方向（含未知 id 回退：旧档 ink/cloud/sand/
                             // obsidian 一律落宣纸墨朱）
}

CalendarThemeTokens calendarThemeTokens(const QString &id)
{
    // 便利口：按系统色 scheme 解析明暗。无 QGuiApplication 实例（部分单测
    // 场景）按浅色，不崩
    bool dark = false;
    if (qobject_cast<const QGuiApplication *>(QCoreApplication::instance()))
        dark = QGuiApplication::styleHints()->colorScheme()
               == Qt::ColorScheme::Dark;
    return calendarThemeTokens(id, dark); // 未知 id 内部回退默认方向
}

} // namespace goodybox
