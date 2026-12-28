// ============================================================
// 域逻辑单元测试：Fluent 主题 token（方向 / 明暗锚点）
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "ui/ThemeColors.h"
#include "ui/theming/FluentTheme.h"

class ThemeTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- FluentTokens（2026-11-19 Fluent 改版；2026-12-10 四方向制——
    // 显式钉住默认方向 paper 断言锚点值，不依赖测试机真实设置）----
    void theme_colors_light_and_dark()
    {
        // 本用例是测试进程首个 fluentTheme 消费点：先钉方向，避免读到
        // 测试机真实设置档（方向真源 = CalendarSettings.appearanceTheme）
        setFluentPaletteDirection(QStringLiteral("paper"));
        const FluentTokens light = fluentTheme(false);
        const FluentTokens dark = fluentTheme(true);
        QVERIFY(!light.dark);
        QVERIFY(dark.dark);
        // 基底：宣纸墨朱浅/深窗底（方向主题色值锚点，真源 = 原型/色卡/）
        QCOMPARE(QByteArray(light.bgBase), QByteArray("#F2EEE6"));
        QCOMPARE(QByteArray(dark.bgBase), QByteArray("#211D17"));
        // 卡面：浅色近纸白 / 深色暖墨卡
        QCOMPARE(QByteArray(light.bgCard), QByteArray("#FBF9F4"));
        QCOMPARE(QByteArray(dark.bgCard), QByteArray("#2A2620"));
        // 文本四档齐全（主/次/三级/禁用），主文本浅深反转
        QVERIFY(light.textPrimary && light.textSecondary
                && light.textTertiary && light.textDisabled);
        QVERIFY(dark.textPrimary && dark.textSecondary
                && dark.textTertiary && dark.textDisabled);
        QCOMPARE(QByteArray(dark.textPrimary), QByteArray("#EDE6D8"));
        QVERIFY(QByteArray(light.textPrimary) != QByteArray(dark.textPrimary));
        // 主色：宣纸墨朱浅=朱砂深档（白字实底）；深=朱砂亮档（墨字实底）
        QCOMPARE(QByteArray(light.accent), QByteArray("#A63D2B"));
        QCOMPARE(QByteArray(dark.accent), QByteArray("#D0764F"));
        QCOMPARE(QByteArray(light.onAccent), QByteArray("#FFFFFF"));
        QCOMPARE(QByteArray(dark.onAccent), QByteArray("#1C1A17"));
        // 低透明选区底（#AARRGGBB）与描边/分隔线齐全
        QVERIFY(QByteArray(light.accentSoft).startsWith("#"));
        QVERIFY(light.cardStroke && *light.cardStroke);
        QVERIFY(dark.cardStroke && *dark.cardStroke);
        QVERIFY(light.divider && *light.divider);
        QVERIFY(dark.divider && *dark.divider);
        // 控件四态齐全（底/描边/悬停/按下）
        QVERIFY(light.ctrlBg && light.ctrlBorder && light.ctrlHover && light.ctrlPressed);
        QVERIFY(dark.ctrlBg && dark.ctrlBorder && dark.ctrlHover && dark.ctrlPressed);
        // 错误/成功语义 + 滚动条两档齐全
        QVERIFY(light.errText && light.errBg && light.successText);
        QVERIFY(dark.errText && dark.errBg && dark.successText);
        QVERIFY(light.scrollThumb && light.scrollThumbHover);
        QVERIFY(dark.scrollThumb && dark.scrollThumbHover);
    }
    // ---- Fluent 方向主题（2026-12-10）：八套表随方向/明暗切换、未知 id
    // 归一化回退 paper、深色套 accent 实底文字为墨字 ----
    void fluent_theme_palette_directions()
    {
        // 设置方向 → token 表随动
        setFluentPaletteDirection(QStringLiteral("gilt"));
        QCOMPARE(QByteArray(fluentTheme(false).accent), QByteArray("#2B5378"));
        QCOMPARE(QByteArray(fluentTheme(true).accent), QByteArray("#D9B45C"));
        setFluentPaletteDirection(QStringLiteral("dusk"));
        QCOMPARE(QByteArray(fluentTheme(false).accent), QByteArray("#6E5588"));
        // 未知 id（含旧档 id）归一化回退默认方向 paper
        setFluentPaletteDirection(QStringLiteral("ink"));
        QCOMPARE(fluentPaletteDirection(), QStringLiteral("paper"));
        QCOMPARE(QByteArray(fluentTheme(false).accent), QByteArray("#A63D2B"));
        QCOMPARE(QByteArray(fluentTheme(false).bgBase), QByteArray("#F2EEE6"));
        // 深色套 accent 实底文字 = 墨字（亮 accent 上白字过不了 4.5:1）
        QCOMPARE(QByteArray(fluentTheme(true).onAccent), QByteArray("#1C1A17"));
        QCOMPARE(QByteArray(fluentTheme(false).onAccent), QByteArray("#FFFFFF"));
        // 方向缓存口直接可读（BoxRenderer 等消费口）
        QCOMPARE(fluentPaletteDirection(), QStringLiteral("paper"));
        // 明暗结构位仍正确
        QVERIFY(!fluentTheme(false).dark);
        QVERIFY(fluentTheme(true).dark);
    }
};

int runThemeTests(int argc, char *argv[])
{
    ThemeTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_theme.moc"
