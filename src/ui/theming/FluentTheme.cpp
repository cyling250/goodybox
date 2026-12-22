#include "FluentTheme.h"

#include "core/calendar/CalendarSettings.h"

#include <QColor>
#include <QWidget>

#ifdef Q_OS_WIN
#include <dwmapi.h>
#include <windows.h>
#endif

namespace goodybox {

QFont uiFluentFont(int pixelSize, QFont::Weight weight)
{
    QFont f;
    f.setFamilies({QStringLiteral("Segoe UI Variable Text"),
                   QStringLiteral("Segoe UI"),
                   QStringLiteral("Microsoft YaHei UI")});
    f.setPixelSize(pixelSize);
    f.setWeight(weight);
    return f;
}

// ---- 方向主题缓存：真源 = CalendarSettings.appearanceTheme（与日历桌面层
// 同键同值）；启动首用从设置加载，设置页保存时经 setFluentPaletteDirection
// 同步。归一化：未知 id（含旧档 ink/cloud/sand）一律落默认方向 paper ----
namespace {

QString s_paletteDirection; // 空 = 尚未初始化

QString normalizedDirection(const QString &id)
{
    if (id == QLatin1String("pine") || id == QLatin1String("gilt")
        || id == QLatin1String("dusk"))
        return id;
    return QStringLiteral("paper"); // 默认方向（含未知 id 回退）
}

QString currentDirection()
{
    if (s_paletteDirection.isEmpty())
        s_paletteDirection =
            normalizedDirection(CalendarSettings::load().appearanceTheme);
    return s_paletteDirection;
}

} // namespace

void setFluentPaletteDirection(const QString &id)
{
    s_paletteDirection = normalizedDirection(id);
}

QString fluentPaletteDirection()
{
    return currentDirection();
}

// ---- 四方向 × 明暗八套数值速查（色值真源 = 原型/色卡/ 四张色卡 + 派生
// 规则见 temp_scripts/script_20261210_233000_fluent_tables.py）：
//   中性色族（窗底/卡面/描边/文本四档/控件四态/滚动条）按方向整体着色——
//   paper 暖纸灰、pine 松青灰、gilt 黛蓝灰、dusk 暮紫灰；
//   accent 浅色=方向深档（白字实底），深色=方向亮档（墨字 #1C1A17 实底，
//   亮 accent 上白字过不了 4.5:1，墨字是唯一达标做法）
//   文本四档沿用 Fluent 官方透明度档预混口径（按各自方向窗底预混）

namespace {

FluentTokens paperTokens(bool dark)
{
    FluentTokens t;
    t.dark = dark;
    if (dark) {
        t.bgBase = "#211D17";         t.bgCard = "#2A2620";           t.bgCardHover = "#343029";
        t.bgSubtle = "#1C1914";       t.cardStroke = "#3B362D";       t.divider = "#343028";
        t.textPrimary = "#EDE6D8";    t.textSecondary = "#A79E8C";    t.textTertiary = "#827A6C";
        t.textDisabled = "#686256";   t.ctrlBg = "#36322B";           t.ctrlBorder = "#504B42";
        t.ctrlHover = "#332E26";      t.ctrlPressed = "#26221C";      t.accent = "#D0764F";
        t.accentHover = "#D68664";    t.accentPressed = "#B16443";    t.accentSoft = "#2ED0764F";
        t.onAccent = "#1C1A17";       t.accentAmber = "#D08A3E";      t.errText = "#E07B68";
        t.errBg = "#2A1A16";          t.successText = "#7FB685";      t.scrollThumb = "#706B60";
        t.scrollThumbHover = "#8B857A";
    } else {
        t.bgBase = "#F2EEE6";         t.bgCard = "#FBF9F4";           t.bgCardHover = "#F5F3ED";
        t.bgSubtle = "#EAE6DE";       t.cardStroke = "#E0DACC";       t.divider = "#E9E4D9";
        t.textPrimary = "#26221B";    t.textSecondary = "#5F594D";    t.textTertiary = "#928D83";
        t.textDisabled = "#B0ABA1";   t.ctrlBg = "#FBF9F4";           t.ctrlBorder = "#CDC8BA";
        t.ctrlHover = "#ECE5D8";      t.ctrlPressed = "#E2DBCF";      t.accent = "#A63D2B";
        t.accentHover = "#B25849";    t.accentPressed = "#923626";    t.accentSoft = "#1FA63D2B";
        t.onAccent = "#FFFFFF";       t.accentAmber = "#D08A3E";      t.errText = "#A63D2B";
        t.errBg = "#F7ECE9";          t.successText = "#3E7346";      t.scrollThumb = "#C4BEB1";
        t.scrollThumbHover = "#A8A397";
    }
    return t;
}

FluentTokens pineTokens(bool dark)
{
    FluentTokens t;
    t.dark = dark;
    if (dark) {
        t.bgBase = "#1D2320";         t.bgCard = "#262D29";           t.bgCardHover = "#303733";
        t.bgSubtle = "#191E1B";       t.cardStroke = "#36403A";       t.divider = "#303833";
        t.textPrimary = "#E6EDE8";    t.textSecondary = "#9AA9A1";    t.textTertiary = "#77847D";
        t.textDisabled = "#606B65";   t.ctrlBg = "#323934";           t.ctrlBorder = "#4B554F";
        t.ctrlHover = "#2F3833";      t.ctrlPressed = "#222824";      t.accent = "#7FB9A2";
        t.accentHover = "#8EC1AD";    t.accentPressed = "#6C9D8A";    t.accentSoft = "#2E7FB9A2";
        t.onAccent = "#1C1A17";       t.accentAmber = "#C9A227";      t.errText = "#D97768";
        t.errBg = "#2A1B18";          t.successText = "#6FBF9A";      t.scrollThumb = "#6B746E";
        t.scrollThumbHover = "#858E88";
    } else {
        t.bgBase = "#EEF1EF";         t.bgCard = "#F8FAF8";           t.bgCardHover = "#F1F4F2";
        t.bgSubtle = "#E6E9E7";       t.cardStroke = "#DCE3DF";       t.divider = "#E5EAE7";
        t.textPrimary = "#1E2622";    t.textSecondary = "#5C6B63";    t.textTertiary = "#8F9A94";
        t.textDisabled = "#ACB5B0";   t.ctrlBg = "#F8FAF8";           t.ctrlBorder = "#C9D0CC";
        t.ctrlHover = "#E2E9E5";      t.ctrlPressed = "#D8DFDB";      t.accent = "#2E6B52";
        t.accentHover = "#4B806A";    t.accentPressed = "#285E48";    t.accentSoft = "#1F2E6B52";
        t.onAccent = "#FFFFFF";       t.accentAmber = "#C9A227";      t.errText = "#A54D48";
        t.errBg = "#F8EDEB";          t.successText = "#2F7256";      t.scrollThumb = "#C0C7C3";
        t.scrollThumbHover = "#A3AAA6";
    }
    return t;
}

FluentTokens giltTokens(bool dark)
{
    FluentTokens t;
    t.dark = dark;
    if (dark) {
        t.bgBase = "#141A24";         t.bgCard = "#1C2430";           t.bgCardHover = "#262E3A";
        t.bgSubtle = "#11161F";       t.cardStroke = "#2C3646";       t.divider = "#262F3D";
        t.textPrimary = "#E7ECF4";    t.textSecondary = "#97A3B4";    t.textTertiary = "#727D8C";
        t.textDisabled = "#5A6472";   t.ctrlBg = "#28303C";           t.ctrlBorder = "#424C5B";
        t.ctrlHover = "#232D3B";      t.ctrlPressed = "#181F2A";      t.accent = "#D9B45C";
        t.accentHover = "#DEBD70";    t.accentPressed = "#B8994E";    t.accentSoft = "#2ED9B45C";
        t.onAccent = "#1C1A17";       t.accentAmber = "#D9B45C";      t.errText = "#E08268";
        t.errBg = "#2A1D19";          t.successText = "#63B8A5";      t.scrollThumb = "#646D7A";
        t.scrollThumbHover = "#808894";
    } else {
        t.bgBase = "#EFF1F4";         t.bgCard = "#F9FAFB";           t.bgCardHover = "#F2F4F5";
        t.bgSubtle = "#E6E9EC";       t.cardStroke = "#DFE3E8";       t.divider = "#E7EAEE";
        t.textPrimary = "#1A2230";    t.textSecondary = "#5D6875";    t.textTertiary = "#9098A1";
        t.textDisabled = "#ADB3BB";   t.ctrlBg = "#F9FAFB";           t.ctrlBorder = "#CBD0D6";
        t.ctrlHover = "#E4E8ED";      t.ctrlPressed = "#DADEE4";      t.accent = "#2B5378";
        t.accentHover = "#496B8B";    t.accentPressed = "#26496A";    t.accentSoft = "#1F2B5378";
        t.onAccent = "#FFFFFF";       t.accentAmber = "#D9B45C";      t.errText = "#A84A3C";
        t.errBg = "#F8EEEA";          t.successText = "#327A6C";      t.scrollThumb = "#C1C6CC";
        t.scrollThumbHover = "#A4A9B1";
    }
    return t;
}

FluentTokens duskTokens(bool dark)
{
    FluentTokens t;
    t.dark = dark;
    if (dark) {
        t.bgBase = "#1B1823";         t.bgCard = "#242130";           t.bgCardHover = "#2E2B3A";
        t.bgSubtle = "#17141E";       t.cardStroke = "#35313F";       t.divider = "#2E2B39";
        t.textPrimary = "#EAE7F0";    t.textSecondary = "#A29DB0";    t.textTertiary = "#7C788A";
        t.textDisabled = "#635F70";   t.ctrlBg = "#302D3C";           t.ctrlBorder = "#4B4754";
        t.ctrlHover = "#2D2937";      t.ctrlPressed = "#201C2A";      t.accent = "#B295CE";
        t.accentHover = "#BBA2D4";    t.accentPressed = "#977FAF";    t.accentSoft = "#2EB295CE";
        t.onAccent = "#1C1A17";       t.accentAmber = "#C9A253";      t.errText = "#DD7E8E";
        t.errBg = "#2A1B21";          t.successText = "#6FAF85";      t.scrollThumb = "#6B6874";
        t.scrollThumbHover = "#86838F";
    } else {
        t.bgBase = "#EEEDF1";         t.bgCard = "#F9F8FA";           t.bgCardHover = "#F3F1F4";
        t.bgSubtle = "#E6E5E9";       t.cardStroke = "#DFDDE4";       t.divider = "#E6E5EA";
        t.textPrimary = "#211E28";    t.textSecondary = "#5E5B6A";    t.textTertiary = "#908E99";
        t.textDisabled = "#ADABB4";   t.ctrlBg = "#F9F8FA";           t.ctrlBorder = "#CCCAD1";
        t.ctrlHover = "#E6E4EB";      t.ctrlPressed = "#DCDAE1";      t.accent = "#6E5588";
        t.accentHover = "#826D99";    t.accentPressed = "#614B78";    t.accentSoft = "#1F6E5588";
        t.onAccent = "#FFFFFF";       t.accentAmber = "#C9A253";      t.errText = "#A03A4E";
        t.errBg = "#F7ECEF";          t.successText = "#3E7351";      t.scrollThumb = "#C2C0C8";
        t.scrollThumbHover = "#A6A4AC";
    }
    return t;
}

} // namespace

FluentTokens fluentTheme(bool dark)
{
    const QString dir = currentDirection();
    if (dir == QLatin1String("pine"))
        return pineTokens(dark);
    if (dir == QLatin1String("gilt"))
        return giltTokens(dark);
    if (dir == QLatin1String("dusk"))
        return duskTokens(dark);
    return paperTokens(dark); // 默认方向（含未知 id 回退）
}

QString fluentInputQss(const FluentTokens &t)
{
    // Fluent 2 现代控件圆角（6px）与悬停边框反馈，保持高密度清晰度
    return QStringLiteral(
        "QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QComboBox {"
        "  background: %1; border: 1px solid %2; border-radius: 6px;"
        "  padding: 5px 10px; color: %3; selection-background-color: %4; }"
        "QLineEdit:hover, QPlainTextEdit:hover, QTextEdit:hover,"
        "QSpinBox:hover, QComboBox:hover {"
        "  border-color: %10; }"
        "QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus,"
        "QSpinBox:focus, QComboBox:focus {"
        "  border-color: %4; background: %5; }"
        "QLineEdit:disabled, QPlainTextEdit:disabled, QTextEdit:disabled,"
        "QSpinBox:disabled, QComboBox:disabled {"
        "  color: %6; background: %5; }"
        // 步进箭头退役（T-139c 用户反馈：看不清且不想要——数字只手输，
        // 键盘上下键仍可增减）：上下按钮宽高压零
        "QSpinBox::up-button, QSpinBox::down-button { width: 0; height: 0; }"
        "QComboBox::drop-down { border: none; width: 24px; }"
        "QComboBox QAbstractItemView { background: %7; color: %3;"
        "  border: 1px solid %8; border-radius: 8px; padding: 3px;"
        "  selection-background-color: %9; }")
        .arg(t.ctrlBg, t.ctrlBorder, t.textPrimary, t.accent, t.bgSubtle,
             t.textDisabled, t.bgCard, t.cardStroke, t.ctrlHover, t.textTertiary);
}

QString fluentTextEditSheet(const QColor &text, const QColor &bg,
                            const QColor &border, const QColor &focusBorder)
{
    // QColor::name() 输出小写十六进制，token 表是大写——toUpper 逐字节还原
    const auto hex = [](const QColor &c) { return c.name().toUpper(); };
    // 两份原模板属性顺序与内边距不同（TranslateCard 的 font-size 靠前/8px，
    // OcrPanel 的靠后/4px），单一模板拼不出两份原字节——按 focusBorder 有效性
    // 分支各走一条逐字模板；:focus 规则以 OcrPanel 四参版拼接口径复刻
    // 字号两分支同归 kFontCaption=12 刻度（原 13px 游离）
    if (!focusBorder.isValid()) {
        return QStringLiteral(
            "QTextEdit { color: %1; font-size: 12px;"
            "  background: %2; border: 1px solid %3; border-radius: 4px;"
            "  padding: 8px; }").arg(hex(text), hex(bg), hex(border));
    }
    return QStringLiteral(
        "QTextEdit { color: %1; background: %2; border: 1px solid %3;"
        "  border-radius: 4px; padding: 4px; font-size: 12px; }"
        "QTextEdit:focus { border-color: %4; }")
        .arg(hex(text), hex(bg), hex(border), hex(focusBorder));
}

QString fluentButtonQss(const FluentTokens &t)
{
    return QStringLiteral(
        "QPushButton { background: %1; border: 1px solid %2; border-radius: 6px;"
        "  padding: 6px 15px; color: %3; }"
        "QPushButton:hover { background: %4; border-color: %13; }"
        "QPushButton:pressed { background: %5; }"
        "QPushButton:disabled { color: %6; background: %7; border-color: %8; }"
        "QPushButton#accentBtn { background: %9; color: %10; border-color: %9;"
        "  font-weight: 600; }"
        "QPushButton#accentBtn:hover { background: %11; border-color: %11; }"
        "QPushButton#accentBtn:pressed { background: %12; border-color: %12; }"
        "QPushButton#accentBtn:disabled { background: %7; border-color: %8;"
        "  color: %6; font-weight: 600; }")
        .arg(t.ctrlBg, t.ctrlBorder, t.textPrimary, t.ctrlHover, t.ctrlPressed,
             t.textDisabled, t.bgSubtle, t.cardStroke, t.accent, t.onAccent,
             t.accentHover, t.accentPressed, t.textTertiary);
}

QString fluentScrollBarQss(const FluentTokens &t)
{
    return QStringLiteral(
        "QScrollBar:vertical { background: transparent; width: 8px; margin: 2px; }"
        "QScrollBar::handle:vertical { background: %1; border-radius: 4px;"
        "  min-height: 32px; }"
        "QScrollBar::handle:vertical:hover { background: %2; }"
        "QScrollBar:horizontal { background: transparent; height: 8px; margin: 2px; }"
        "QScrollBar::handle:horizontal { background: %1; border-radius: 4px;"
        "  min-width: 32px; }"
        "QScrollBar::handle:horizontal:hover { background: %2; }"
        "QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }"
        "QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }")
        .arg(t.scrollThumb, t.scrollThumbHover);
}

// 菜单基线（托盘菜单/右键菜单，2026-12-10 四方向落地起收编——此前是全应用
// 唯一未改版死角：QMenu 走系统原生样式，不随方向也不随明暗）。悬停态 =
// 方向悬停底 + accent 文字（与色卡 mock 一致，Fluent 菜单悬停特征的
// 方向化表达）；窗底用 bgCard（菜单是卡片层级浮层，非窗体）
QString fluentMenuQss(const FluentTokens &t)
{
    return QStringLiteral(
        "QMenu { background: %1; color: %2; border: 1px solid %3;"
        "  border-radius: 10px; padding: 6px; }"
        "QMenu::item { background: transparent; padding: 7px 28px 7px 14px;"
        "  border-radius: 6px; }"
        "QMenu::item:selected { background: %4; color: %5; }"
        "QMenu::item:disabled { color: %6; }"
        "QMenu::separator { height: 1px; background: %7; margin: 5px 8px; }"
        "QMenu::icon { padding-left: 6px; }")
        .arg(t.bgCard, t.textPrimary, t.cardStroke, t.ctrlHover, t.accent,
             t.textDisabled, t.divider);
}

// 系统「减少动态」探测的单一出处（声明见 FluentTheme.h fluent 区）。
// 收编 TranslateCard/OcrPanel/CalendarTodoPanel 三份逐字同构的局部实现，
// 探测失败口径与三处先例一致：按允许动画，不因误判卡死终态
namespace fluent {

bool clientAreaAnimationEnabled()
{
#ifdef Q_OS_WIN
    BOOL enabled = TRUE;
    if (!SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0))
        return true; // 探测失败按允许动画（三处先例一致口径）
    return enabled != FALSE;
#else
    return false;
#endif
}

} // namespace fluent

void applyFluentWindowChrome(QWidget *window, bool dark)
{
#ifdef Q_OS_WIN
    if (!window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd)
        return;
    // 深浅色标题栏（属性 20，Win10 20H1+；失败时回退属性 19 兼容 Win10 1809–1909）
    const BOOL darkVal = dark ? TRUE : FALSE;
    if (FAILED(DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE,
                                     &darkVal, sizeof(darkVal)))) {
        constexpr DWORD kDwmwaUseImmersiveDarkModeBefore20H1 = 19;
        DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkModeBefore20H1,
                              &darkVal, sizeof(darkVal));
    }
    // Win11 窗口标准圆角（属性 33 = DWMWCP_ROUND = 2；Win10 静默忽略）
    constexpr DWORD kDwmwaWindowCornerPreference = 33;
    const int cornerPref = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &cornerPref,
                          sizeof(cornerPref));
    // Mica backdrop（属性 38 = DWMSBT_MAINWINDOW，Win11 22H2+；旧系统/失败
    // 静默回退：窗口底色取 bgBase 官方回退固色即可）
    const int backdrop = 2;
    DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop,
                          sizeof(backdrop));
#else
    Q_UNUSED(window);
    Q_UNUSED(dark);
#endif
}

} // namespace goodybox
