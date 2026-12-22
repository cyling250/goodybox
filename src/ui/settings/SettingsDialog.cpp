#include "SettingsDialog.h"
#include "SyncAccountDialogs.h"
#include "ElasticNavIndicator.h"
#include "HotkeyButton.h"
#include "SettingCard.h"
#include "ToggleSwitch.h"
#include "app/AppServices.h"
#include "core/calendar/CalendarSettings.h"
#include "core/calendar/CalendarTheme.h"
#include "core/hotkey/HotKeyNames.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "ui/ThemeColors.h"
#include "ui/theming/FluentTheme.h"
#include "ui/theming/Motion.h"

#include <algorithm>
#include <functional>

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QListWidget>
#include <QPainter>
#include <QSignalBlocker>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyleHints>
#include <QTimer>
#include <QUrl>
#include <QToolButton>
#include <QVBoxLayout>

namespace goodybox {

// services 可为空（单测场景，日历功能按钮全部静默；即时广播跳过）；主题
// 跟随系统明暗，QSS 全量重设（applyTheme）

SettingsDialog::SettingsDialog(AppServices *services, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    setWindowTitle("GoodyBox 设置");
    setMinimumSize(880, 600);
    // 尺寸随主屏可用区域自适应（T-098 用户反馈：固定 920×660 在 150% DPI
    // 高分屏上对桌面日历/快捷键等长页面偏紧，页面滚动条频繁出现）：按可用
    // 高度 ~86% / 宽度 ~72% 放宽，钳上限 1120×880、下限维持 920×660 设计
    // 基准（物理小屏不受影响，最小尺寸兜底）
    const QRect avail = QGuiApplication::primaryScreen()->availableGeometry();
    resize(qBound(920, int(avail.width() * 0.72), 1120),
           qBound(660, int(avail.height() * 0.86), 880));
    setObjectName("settingsDialog");

    // 主题化（跟随系统明暗）：P-022——自定义类一律 objectName ID 选择器；
    // Qt 内置类用类型选择器
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
            this, &SettingsDialog::applyTheme);

    // 文本编辑提交防抖（QPlainTextEdit 每键触发 textChanged，400ms 合帧落盘）
    m_textCommitTimer.setSingleShot(true);
    m_textCommitTimer.setInterval(400);
    connect(&m_textCommitTimer, &QTimer::timeout, this, &SettingsDialog::commitSettings);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    // ---- 内容区：左导航 + 右滚动页 ----
    auto *content = new QHBoxLayout;
    content->setContentsMargins(0, 0, 0, 0);
    content->setSpacing(0);

    auto *navPanel = new QWidget(this);
    navPanel->setObjectName("settingsNav");
    navPanel->setFixedWidth(210);
    auto *navLayout = new QVBoxLayout(navPanel);
    navLayout->setContentsMargins(12, 20, 12, 16);
    navLayout->setSpacing(10);

    auto *navTitle = new QLabel(QStringLiteral("设置"), navPanel);
    navTitle->setObjectName("navTitle");
    navLayout->addWidget(navTitle);

    m_nav = new QListWidget(navPanel);
    m_nav->setObjectName("settingsNavList");
    m_nav->setFrameShape(QFrame::NoFrame);
    m_nav->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_nav->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff); // 9 个固定分类永不需滚
    // T-140 用户指定九项顺序（快捷键并入通用；智能体更名 GAH智能体；
    // 截图与贴图更名截图）
    m_nav->addItem(QStringLiteral("通用"));
    m_nav->addItem(QStringLiteral("GAH智能体"));
    m_nav->addItem(QStringLiteral("桌面日历"));
    m_nav->addItem(QStringLiteral("收纳盒"));
    m_nav->addItem(QStringLiteral("截图"));
    m_nav->addItem(QStringLiteral("翻译"));
    m_nav->addItem(QStringLiteral("全盘秒搜"));
    m_nav->addItem(QStringLiteral("活动监控"));
    m_nav->addItem(QStringLiteral("同步"));

    // 弹性侧划线（T-120）：左导航竖直弹性指示条，与 GAH 网页侧边栏同物理
    // 口径（前沿 300/20 过冲、后沿 90/17 收拢）；先于 setCurrentRow 创建，
    // 首定位瞬移不播动画
    m_navIndicator = new ElasticNavIndicator(m_nav);
    connect(m_nav, &QListWidget::currentRowChanged, m_navIndicator,
            &ElasticNavIndicator::followRow);

    m_pages = new QStackedWidget(this);
    m_pages->setObjectName("settingsPages");
    const auto wrapInScroll = [](QWidget *page) {
        auto *scroll = new QScrollArea;
        scroll->setObjectName("settingsPageScroll");
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(page);
        return scroll;
    };
    m_pages->addWidget(wrapInScroll(buildGeneralPage()));
    m_pages->addWidget(wrapInScroll(buildGoodyPage()));
    m_pages->addWidget(wrapInScroll(buildCalendarPage()));
    m_pages->addWidget(wrapInScroll(buildBoxPage()));
    m_pages->addWidget(wrapInScroll(buildCapturePage()));
    m_pages->addWidget(wrapInScroll(buildTranslatePage()));
    m_pages->addWidget(wrapInScroll(buildSearchPage()));
    m_pages->addWidget(wrapInScroll(buildMonitorPage()));
    m_pages->addWidget(wrapInScroll(buildSyncPage()));

    connect(m_nav, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    // 页切换淡入（T-146 Apple 动效）：新页 360ms 减速淡入单主角呈现，reduced 直达
    connect(m_pages, &QStackedWidget::currentChanged, m_pages, [this](int) {
        if (m_pages->currentWidget())
            motion::fadeIn(m_pages->currentWidget());
    });
    m_nav->setCurrentRow(0);

    navLayout->addWidget(m_nav, 1); // 吃满纵向：sizeHint 矮于 QSS 条目实际高，短了会出滚动条
    content->addWidget(navPanel);
    content->addWidget(m_pages, 1);
    rootLayout->addLayout(content, 1);

    // ---- 即时生效：控件变更 → commitSettings（连接置后，避开构建期
    // setCurrentIndex 等触发的多余提交；commitSettings 内另有控件齐套防御） ----
    const std::initializer_list<QWidget *> instantControls = {
        m_domainEdit, m_termsEdit,
        m_dirEdit, m_monEnabledSwitch, m_monOcrSwitch, m_monIdleSpin, m_monRetentionSpin,
        m_calLunarSwitch, m_calWeekNumSwitch, m_calEventsSwitch,
        m_calGuideSwitch, m_calListSwitch, m_calFontSpin, m_calRemindSpin,
        m_calThemeCombo, m_calOpacitySlider, m_colorModeCombo,
    };
    for (QWidget *w : instantControls)
        connectInstant(w);

    applyTheme();
}

void SettingsDialog::openCalendarPage()
{
    // T-140 重排后桌面日历=导航第 3 项（通用/GAH智能体/桌面日历）
    m_nav->setCurrentRow(2);
}

// 关闭前冲刷：文本防抖窗口期内关窗（Esc/标题栏 ✕）不丢最后一次编辑
void SettingsDialog::done(int r)
{
    flushPendingCommit();
    QDialog::done(r);
}

// T-146 Apple 动效：开窗淡入 360ms 减速（系统减少动态时直入，见 motion::windowIn）
void SettingsDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    motion::windowIn(this);
}

void SettingsDialog::scheduleTextCommit()
{
    m_textCommitTimer.start();
}

void SettingsDialog::flushPendingCommit()
{
    if (m_textCommitTimer.isActive()) {
        m_textCommitTimer.stop();
        commitSettings();
    }
}

// 按控件类型连接变更信号 → commitSettings（ToggleSwitch 是 QAbstractButton
// 派生，命中 toggled 分支）
void SettingsDialog::connectInstant(QWidget *w)
{
    if (auto *b = qobject_cast<QAbstractButton *>(w))
        connect(b, &QAbstractButton::toggled, this, &SettingsDialog::commitSettings);
    else if (auto *c = qobject_cast<QComboBox *>(w))
        connect(c, &QComboBox::currentIndexChanged, this, &SettingsDialog::commitSettings);
    else if (auto *sp = qobject_cast<QSpinBox *>(w))
        connect(sp, &QSpinBox::valueChanged, this, &SettingsDialog::commitSettings);
    else if (auto *sl = qobject_cast<QSlider *>(w))
        connect(sl, &QSlider::valueChanged, this, &SettingsDialog::commitSettings);
    else if (auto *le = qobject_cast<QLineEdit *>(w))
        connect(le, &QLineEdit::editingFinished, this, &SettingsDialog::commitSettings);
    else if (auto *pe = qobject_cast<QPlainTextEdit *>(w))
        connect(pe, &QPlainTextEdit::textChanged, this, &SettingsDialog::scheduleTextCommit);
}

// 即时生效提交：表单当前值 → Settings / CalendarSettings → 广播。开窗期间
// 每次变更都会走到这里（文本编辑经 400ms 防抖合并）
void SettingsDialog::commitSettings()
{
    // 控件齐套防御：任何分页控件为空说明构建未完成，不落盘
    if (!m_domainEdit || !m_calFontSpin || !m_calRemindSpin || !m_calThemeCombo
        || !m_calOpacitySlider || !m_colorModeCombo)
        return;

    Settings &s = Settings::instance();
    s.beginBatch(); // T-071：~20 个 setter 合并为一次整 INI 落盘（endBatch 收口）
    // T-120：大模型 API 四项已移驻网页「智能体设置」（config.json provider 节
    // 唯一真源，本对话框不再写 INI API 键）
    s.setTranslateDomains(parseDomains());
    s.setTranslateTerms(parseTerms());
    s.setPinSaveDir(m_dirEdit->text().trimmed());
    s.setMonitorEnabled(m_monEnabledSwitch->isChecked());
    s.setMonitorOcrSnapshot(m_monOcrSwitch->isChecked());
    s.setMonitorIdleThresholdSec(m_monIdleSpin->value());
    s.setMonitorRetentionDays(m_monRetentionSpin->value());
    s.setUiColorMode(m_colorModeCombo->currentData().toString()); // T-137 颜色模式
    // Goody 模型/权限/总结配置已随 dsh 常驻服务交由其自身设置管理（T-074）；
    // 悬浮球开关已随球退役，本页无 dsh 写盘项
    s.endBatch(); // 批量写收口：一次整 INI sync（其后日历 JSON 与广播不变）

    // 桌面日历：load→改→save 只覆写本页暴露的字段；几何(x/y/width/height)
    // 与 showNextMonthPill 取磁盘最新值。写入 JSON 后经能力槽通知宿主重载重绘
    CalendarSettings cal = CalendarSettings::load();
    cal.showLunar = m_calLunarSwitch->isChecked();
    cal.showWeekNumbers = m_calWeekNumSwitch->isChecked();
    cal.showEvents = m_calEventsSwitch->isChecked();
    cal.showGuide = m_calGuideSwitch->isChecked();
    cal.hidden = !m_calListSwitch->isChecked();
    cal.fontScale = m_calFontSpin->value();
    cal.remindLeadMinutes = m_calRemindSpin->value(); // T-088：全局默认提前量
    cal.appearanceTheme = m_calThemeCombo->currentData().toString(); // T-103 外观
    cal.appearanceOpacity = m_calOpacitySlider->value(); // 20–100（%）
    cal.save();
    // Fluent 层方向缓存同步（2026-12-10 四方向制：菜单/对话框与日历桌面层
    // 同键同方向）；先于 settingsChanged 广播，托盘菜单重取时已换表
    setFluentPaletteDirection(cal.appearanceTheme);
    if (m_services && m_services->calendarApplySettings)
        m_services->calendarApplySettings();

    // 主题/颜色模式变化实时重绘本对话框（T-137：QSS 全量重设，任何提交都
    // 重跑一次，方向或明暗变了即换肤，没变则无害）
    applyTheme();

    // 即时生效广播：有缓存外观的模块重应用（原 Accepted 后统一广播的路径，
    // 改版后由这里逐次触发；m_services 为空=单测场景跳过）
    if (m_services)
        m_services->notifySettingsChanged();
}

// ---- 各页构建 ----

namespace {
// 页面骨架：页标题 + 纵排分组容器（滚动包裹在构造里完成）
QWidget *newPage(const QString &title)
{
    auto *page = new QWidget;
    page->setObjectName("settingsPage");
    auto *lay = new QVBoxLayout(page);
    // 留白（Win11 设置密度）：左右 36 对齐导航视觉重心，分组间距 18
    lay->setContentsMargins(36, 30, 36, 28);
    lay->setSpacing(18);
    auto *titleLabel = new QLabel(title, page);
    titleLabel->setObjectName("settingsPageTitle");
    lay->addWidget(titleLabel);
    lay->addSpacing(6);
    return page;
}

// 提示行：自动换行小字（色取 textTertiary 档）
QLabel *makeHint(const QString &text)
{
    auto *label = new QLabel(text);
    label->setObjectName("settingsHint");
    label->setWordWrap(true);
    return label;
}

// 五个全局热键的单一数据源（T-097）：标题/描述含中文必须 QString::fromUtf8
// 解码（P-094 同族），getter/save 挂 Settings::instance()（单例引用稳定）。
// saveHotkeySetting/buildHotkeysPage/恢复默认三链全部走这张表，新增热键只加一行
struct HotkeySpec
{
    const char *name;
    const char *title;
    const char *desc;
    quint32 defVk;
    quint32 defMods;
    std::function<quint32()> getVk;
    std::function<quint32()> getMods;
    std::function<void(quint32, quint32)> save;
};
const HotkeySpec kHotkeySpecs[] = {
    // capture 的 setter 分离（vk/mods 各一行），一个 save lambda 里连调两个
    {"capture", "全局截图", "截取屏幕选区", 0x70, 0x0000, // F1
     [] { return Settings::instance().captureHotKeyVk(); },
     [] { return Settings::instance().captureHotKeyModifiers(); },
     [](quint32 vk, quint32 mods) {
         Settings &s = Settings::instance();
         s.setCaptureHotKeyVk(vk);
         s.setCaptureHotKeyModifiers(mods);
     }},
    {"pin", "贴图", "把剪贴板最新图片贴到屏幕", 0x72, 0x0000, // F3
     [] { return Settings::instance().pinHotKeyVk(); },
     [] { return Settings::instance().pinHotKeyModifiers(); },
     [](quint32 vk, quint32 mods) { Settings::instance().setPinHotKey(vk, mods); }},
    {"selectionTranslate", "划词翻译", "选中文本后弹翻译卡片", 0x54, 0x0002, // Ctrl+T
     [] { return Settings::instance().selectionTranslateHotKeyVk(); },
     [] { return Settings::instance().selectionTranslateHotKeyModifiers(); },
     [](quint32 vk, quint32 mods) {
         Settings::instance().setSelectionTranslateHotKey(vk, mods);
     }},
    {"dsh", "打开 GAH 管家", "唤起智能体网页（七栏目）", 0x47, 0x0002, // Ctrl+G
     [] { return Settings::instance().dshHotKeyVk(); },
     [] { return Settings::instance().dshHotKeyModifiers(); },
     [](quint32 vk, quint32 mods) { Settings::instance().setDshHotKey(vk, mods); }},
    {"search", "全盘文件秒搜", "唤起全盘文件名搜索迷你框", 0x51, 0x0002, // Ctrl+Q
     [] { return Settings::instance().searchHotKeyVk(); },
     [] { return Settings::instance().searchHotKeyModifiers(); },
     [](quint32 vk, quint32 mods) { Settings::instance().setSearchHotKey(vk, mods); }},
};
} // namespace

// 通用页（T-140 重构）：应用（仅开机启动——GoodyBox 简介卡与快捷键页的
// 独立入口按用户裁决移除）→ 外观（主题+颜色模式）→ 快捷键（热键录入组自
// 「快捷键」独立页整体迁入，含恢复默认与状态行）。开机启动开关即点即写
// 注册表（HKCU Run），不经 commitSettings（自有持久化路径），文案按钮自翻转
QWidget *SettingsDialog::buildGeneralPage()
{
    auto *page = newPage(QStringLiteral("通用"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    auto *group = new SettingCardGroup(QStringLiteral("应用"), page);
    lay->addWidget(group);

    auto *autoCard = new SettingCard(
        QStringLiteral("开机启动"),
        QStringLiteral("登录 Windows 时自动在后台运行 GoodyBox（托盘常驻）"), page);
    m_autoStart = new QPushButton(autoCard);
    updateAutoStartButton();
    connect(m_autoStart, &QPushButton::clicked, page, [this] {
        Settings &s = Settings::instance();
        s.setAutoStartEnabled(!s.autoStartEnabled());
        updateAutoStartButton();
    });
    autoCard->setTrailingWidget(m_autoStart);
    group->addCard(autoCard);

    // GitHub 更新令牌（私有仓 2026-12-11）：检查更新与安装包下载带 Bearer
    // 凭据（UpdateChecker/Downloader 每次现读 ini，此卡写完即生效）；公开仓
    // 留空 = 匿名访问同旧版。token 敏感：回显用 PasswordEchoOnEdit（编辑时
    // 明文可核对，失焦遮盖），自有持久化不经 commitSettings
    auto *tokenCard = new SettingCard(
        QStringLiteral("GitHub 更新令牌"),
        QStringLiteral("仓库私有时检查更新需凭据：GitHub → Settings → Developer "
                       "settings → Fine-grained tokens（对本仓库只读，Contents: "
                       "Read-only）。仓库公开可留空"), page);
    auto *tokenEdit = new QLineEdit(tokenCard);
    tokenEdit->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    tokenEdit->setFixedWidth(220);
    tokenEdit->setPlaceholderText(QStringLiteral("github_pat_…（留空=匿名）"));
    tokenEdit->setText(Settings::instance().updateGithubToken());
    connect(tokenEdit, &QLineEdit::editingFinished, tokenEdit, [tokenEdit] {
        Settings::instance().setUpdateGithubToken(tokenEdit->text().trimmed());
    });
    tokenCard->setTrailingWidget(tokenEdit);
    group->addCard(tokenCard);

    // ---- 外观（主题=配色方向，T-140 用户改名；颜色模式浅/深） ----
    auto *appearanceGroup = new SettingCardGroup(QStringLiteral("外观"), page);
    lay->addWidget(appearanceGroup);

    auto *themeCard = new SettingCard(
        QStringLiteral("主题"),
        QStringLiteral("全局配色：日历、收纳盒、菜单与 GAH 网页；切换即时生效"), page);
    m_calThemeCombo = new QComboBox(themeCard);
    for (const QString &id : calendarThemeIds()) {
        // T-139b 用户裁决：下拉不配色示例（渲染不可靠），纯文字项
        m_calThemeCombo->addItem(calendarThemeTitle(id), id);
    }
    const CalendarSettings cal = CalendarSettings::load();
    const qsizetype themeIdx = calendarThemeIds().indexOf(cal.appearanceTheme);
    m_calThemeCombo->setCurrentIndex(themeIdx < 0 ? 0 : int(themeIdx));
    m_calThemeCombo->setMinimumWidth(150);
    themeCard->setTrailingWidget(m_calThemeCombo);
    appearanceGroup->addCard(themeCard);

    auto *modeCard = new SettingCard(
        QStringLiteral("颜色模式"),
        QStringLiteral("浅色 / 深色界面；跟随系统时随 Windows 深浅色自动切换"), page);
    m_colorModeCombo = new QComboBox(modeCard);
    m_colorModeCombo->addItem(QStringLiteral("跟随系统"), QStringLiteral("system"));
    m_colorModeCombo->addItem(QStringLiteral("浅色"), QStringLiteral("light"));
    m_colorModeCombo->addItem(QStringLiteral("深色"), QStringLiteral("dark"));
    const QString mode = Settings::instance().uiColorMode();
    const int modeIdx = m_colorModeCombo->findData(mode);
    m_colorModeCombo->setCurrentIndex(modeIdx < 0 ? 0 : modeIdx);
    m_colorModeCombo->setMinimumWidth(150);
    modeCard->setTrailingWidget(m_colorModeCombo);
    appearanceGroup->addCard(modeCard);

    // ---- 快捷键（T-140：自「快捷键」独立页整体迁入为通用第三组；五键
    // 录入+恢复默认+状态行，逻辑与持久化路径原样） ----
    auto *hotkeyGroup = new SettingCardGroup(QStringLiteral("全局快捷键"), page);
    lay->addWidget(hotkeyGroup);

    for (const HotkeySpec &spec : kHotkeySpecs) {
        const QString name = QString::fromLatin1(spec.name);
        const quint32 vk = spec.getVk();
        const quint32 mods = spec.getMods();
        // 卡片标题/描述含中文：必须按 UTF-8 解码（fromLatin1 会把每个
        // UTF-8 字节当西文字符，界面成串乱码，P-094 同族）
        auto *card = new SettingCard(QString::fromUtf8(spec.title),
                                     QString::fromUtf8(spec.desc), page);
        auto *btn = new HotkeyButton(card);
        btn->setMinimumWidth(190);
        btn->setKey(vk, mods);
        connect(btn, &QPushButton::clicked, page, [this, name, btn] {
            m_hotkeyBefore.insert(name, {btn->vk(), btn->modifiers()}); // 录入前留档
        });
        connect(btn, &HotkeyButton::keyChanged, page,
                [this, name, btn](quint32 vk, quint32 mods) {
                    QString err;
                    // 语义色与「测试连接」状态行同口径：失败红字（errText），
                    // 成功/中性灰档（textTertiary）——原先统一灰档，失败与
                    // 普通提示视觉权重相同，用户易漏看
                    const FluentTokens t = fluentTheme(uiColorSchemeDark());
                    if (m_services && m_services->rebindHotKey(name, vk, mods, &err)) {
                        saveHotkeySetting(name, vk, mods); // 失败不落盘，绑定居旧键位
                        m_hotkeyStatus->setText(
                            QStringLiteral("已生效：%1").arg(btn->text()));
                        m_hotkeyStatus->setStyleSheet(
                            QStringLiteral("color: %1;").arg(t.textTertiary));
                    } else {
                        const auto before = m_hotkeyBefore.value(name);
                        btn->setKey(before.first, before.second); // 回显旧键位
                        m_hotkeyStatus->setText(
                            QStringLiteral("改键失败：%1").arg(err));
                        m_hotkeyStatus->setStyleSheet(
                            QStringLiteral("color: %1;").arg(t.errText));
                    }
                });
        card->setTrailingWidget(btn);
        m_hotkeyButtons.insert(name, btn);
        hotkeyGroup->addCard(card);
    }

    // 恢复默认：五键回出厂组合（个别被占用失败者就地报错并保留现值）
    auto *resetCard = new SettingCard(
        QStringLiteral("恢复默认键位"),
        QStringLiteral("F1 截图 · F3 贴图 · Ctrl+T 划词 · Ctrl+G Harness · Ctrl+Q 秒搜"),
        page);
    auto *resetBtn = new QPushButton(QStringLiteral("恢复默认"), resetCard);
    connect(resetBtn, &QPushButton::clicked, page, [this] {
        QStringList failed;
        for (const HotkeySpec &spec : kHotkeySpecs) {
            const QString name = QString::fromLatin1(spec.name);
            QString err;
            if (m_services && m_services->rebindHotKey(name, spec.defVk, spec.defMods, &err)) {
                saveHotkeySetting(name, spec.defVk, spec.defMods);
                if (auto *btn = m_hotkeyButtons.value(name))
                    btn->setKey(spec.defVk, spec.defMods);
            } else {
                failed << err;
            }
        }
        // 语义色同「测试连接」状态行口径（部分失败红字，全成灰档）
        const FluentTokens t = fluentTheme(uiColorSchemeDark());
        m_hotkeyStatus->setText(failed.isEmpty()
                                    ? QStringLiteral("已恢复默认键位")
                                    : QStringLiteral("部分失败：%1").arg(failed.join(QStringLiteral("；"))));
        m_hotkeyStatus->setStyleSheet(
            QStringLiteral("color: %1;").arg(failed.isEmpty() ? t.textTertiary : t.errText));
    });
    resetCard->setTrailingWidget(resetBtn);
    hotkeyGroup->addCard(resetCard);

    m_hotkeyStatus = makeHint(QStringLiteral(
        "点击键位按钮后按下新组合即生效；Esc 取消录入；冲突会被拒绝并回滚原键位。"));
    lay->addWidget(m_hotkeyStatus);

    lay->addStretch();
    return page;
}

// ---- 收纳盒页（T-137 自通用页拆出独立成页；T-069b 菜单精简：托盘
// 「收纳盒管理/隐藏收纳盒」的等价入口） ----
QWidget *SettingsDialog::buildBoxPage()
{
    auto *page = newPage(QStringLiteral("收纳盒"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    auto *boxGroup = new SettingCardGroup(QStringLiteral("收纳盒"), page);
    lay->addWidget(boxGroup);

    auto *boxManageCard = new SettingCard(
        QStringLiteral("收纳盒管理"),
        QStringLiteral("新建空盒 / 绑定文件夹 / 改名 / 解除绑定 / 调整位置和列数"), page);
    auto *boxManageBtn = new QPushButton(QStringLiteral("打开"), boxManageCard);
    connect(boxManageBtn, &QPushButton::clicked, this, [this] {
        if (m_services && m_services->boxOpenManager)
            m_services->boxOpenManager();
    });
    boxManageCard->setTrailingWidget(boxManageBtn);
    boxGroup->addCard(boxManageCard);

    auto *boxVisCard = new SettingCard(
        QStringLiteral("显示收纳盒"),
        QStringLiteral("全部显示或全部隐藏（盒头 ✛ 也可单独调整）"), page);
    m_boxVisibleSwitch = new ToggleSwitch(boxVisCard);
    m_boxVisibleSwitch->setChecked(m_services && m_services->boxAnyVisible
                                       ? m_services->boxAnyVisible()
                                       : true);
    connect(m_boxVisibleSwitch, &QAbstractButton::toggled, this, [this](bool visible) {
        if (m_services && m_services->boxSetVisible)
            m_services->boxSetVisible(visible); // 即时槽调用，不经 commitSettings
    });
    boxVisCard->setTrailingWidget(m_boxVisibleSwitch);
    boxGroup->addCard(boxVisCard);

    lay->addStretch();
    return page;
}

// ---- 快捷键页（T-097）：五个全局热键的录入卡片 + 恢复默认。点击右侧按钮
// 进入录入，按下新组合经 AppServices::rebindHotKey 即时重绑（注册失败自动
// 回滚旧键位）并持久化到 Settings；占用/冲突原因就地红字显示。路由回调按
// id 映射与键位无关，重绑后无需通知模块 ———

// 改键持久化分发（名字 = kHotkeySpecs 登记名；Settings 键见热键段注释）
void SettingsDialog::saveHotkeySetting(const QString &name, quint32 vk, quint32 mods)
{
    for (const HotkeySpec &spec : kHotkeySpecs) {
        if (name == QLatin1String(spec.name)) {
            spec.save(vk, mods);
            return;
        }
    }
    // 未命中静默返回（原语义：未知名字不落盘）
}

// 截图与贴图页：贴图默认保存目录。留空 = F3 不自动落盘；目录不存在由
// PinWindow 落盘侧 mkpath 兜底（PinWindow.cpp:129 saveToDefaultDir），此处不校验
QWidget *SettingsDialog::buildCapturePage()
{
    auto *page = newPage(QStringLiteral("截图与贴图"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    auto *group = new SettingCardGroup(QStringLiteral("截图与贴图"), page);
    lay->addWidget(group);

    auto *dirCard = new SettingCard(
        QStringLiteral("贴图默认保存文件夹"),
        QStringLiteral("关闭贴图（F3）时自动把原图存到此文件夹；留空则不自动保存"), page);
    auto *dirRow = new QWidget(dirCard);
    auto *dirLay = new QHBoxLayout(dirRow);
    dirLay->setContentsMargins(0, 0, 0, 0);
    dirLay->setSpacing(8);
    m_dirEdit = new QLineEdit(Settings::instance().pinSaveDir(), dirRow);
    m_dirEdit->setPlaceholderText("留空不自动保存");
    m_dirEdit->setMinimumWidth(280);
    dirLay->addWidget(m_dirEdit);
    auto *browseBtn = new QPushButton("浏览...", dirRow);
    dirLay->addWidget(browseBtn);
    connect(browseBtn, &QPushButton::clicked, page, [this] {
        const QString dir = QFileDialog::getExistingDirectory(
            this, "选择贴图默认保存文件夹", m_dirEdit->text().trimmed());
        if (!dir.isEmpty())
            m_dirEdit->setText(dir);
    });
    dirCard->setTrailingWidget(dirRow);
    group->addCard(dirCard);

    lay->addStretch();
    return page;
}

// 翻译页：领域/术语表注入项 + 记录 + 参数。「大模型 API」卡片组 T-096 移驻
// 智能体页、T-120 再移驻网页「智能体设置」（config.json provider 节唯一真源）
// ——本页不再有凭据项，翻译消费方经 Settings 读同一份配置
QWidget *SettingsDialog::buildTranslatePage()
{
    auto *page = newPage(QStringLiteral("翻译"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    // ---- 翻译领域与术语 ----
    auto *termGroup = new SettingCardGroup(QStringLiteral("翻译领域与术语"), page);
    lay->addWidget(termGroup);

    auto *domainCard = new SettingCard(
        QStringLiteral("领域"),
        QStringLiteral("逗号分隔，注入提示词让模型按领域术语翻译，可留空"), page);
    m_domainEdit = new QLineEdit(Settings::instance().translateDomains().join(", "), domainCard);
    m_domainEdit->setPlaceholderText("如：医学, 法律, 计算机");
    m_domainEdit->setMinimumWidth(320);
    domainCard->setTrailingWidget(m_domainEdit);
    termGroup->addCard(domainCard);

    auto *termsCard = new SettingCard(
        QStringLiteral("专有名词翻译对"),
        QStringLiteral("每行一条：原文=译文，整体注入提示词强制按术语表翻译"), page);
    m_termsEdit = new QPlainTextEdit(termsCard);
    QString termLines;
    for (const auto &term : Settings::instance().translateTerms())
        termLines += term.first + "=" + term.second + "\n";
    m_termsEdit->setPlainText(termLines);
    m_termsEdit->setPlaceholderText(
        "每行一条：原文=译文\n如：\nworkflow=工作流\nmyocardial infarction=心肌梗死");
    m_termsEdit->setFixedHeight(88);
    m_termsEdit->setMinimumWidth(400);
    termsCard->setTrailingWidget(m_termsEdit);
    termGroup->addCard(termsCard);

    lay->addStretch();
    return page;
}

// 活动监控页：双开关（隐私影响全写在卡片描述，总开关默认关）+ 参数卡片组
QWidget *SettingsDialog::buildMonitorPage()
{
    auto *page = newPage(QStringLiteral("活动监控"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    auto *recordGroup = new SettingCardGroup(QStringLiteral("记录"), page);
    lay->addWidget(recordGroup);

    auto *enabledCard = new SettingCard(
        QStringLiteral("开启活动监控"),
        QStringLiteral("在本地记录你输入的文字与使用的窗口，供 DeepSeek Harness 生成"
                       "「本日工作记录」。数据只存本机，生成总结时当日摘要会"
                       "发送给所配的大模型 API。"), page);
    m_monEnabledSwitch = new ToggleSwitch(enabledCard);
    m_monEnabledSwitch->setChecked(Settings::instance().monitorEnabled());
    enabledCard->setTrailingWidget(m_monEnabledSwitch);
    recordGroup->addCard(enabledCard);

    auto *ocrCard = new SettingCard(
        QStringLiteral("中文上屏 OCR 快照"),
        QStringLiteral("全局键盘钩子拿不到输入法的上屏中文，只能记录拼音。开启后"
                       "检测到中文上屏（按空格/回车）会截取前台窗口做本地 OCR，"
                       "识别出新增文字后立即删除截图。"), page);
    m_monOcrSwitch = new ToggleSwitch(ocrCard);
    m_monOcrSwitch->setChecked(Settings::instance().monitorOcrSnapshot());
    ocrCard->setTrailingWidget(m_monOcrSwitch);
    recordGroup->addCard(ocrCard);

    auto *paramGroup = new SettingCardGroup(QStringLiteral("参数"), page);
    lay->addWidget(paramGroup);

    auto *idleCard = new SettingCard(QStringLiteral("判定离开的空闲时长"),
                                     QStringLiteral("键鼠无输入超过该时长即判定离开，工作时长不再累计"), page);
    m_monIdleSpin = new QSpinBox(idleCard);
    m_monIdleSpin->setRange(10, 3600);
    m_monIdleSpin->setSuffix(QStringLiteral(" 秒"));
    m_monIdleSpin->setValue(Settings::instance().monitorIdleThresholdSec());
    m_monIdleSpin->setMinimumWidth(130);
    idleCard->setTrailingWidget(m_monIdleSpin);
    paramGroup->addCard(idleCard);

    auto *retCard = new SettingCard(QStringLiteral("日志保留天数"),
                                    QStringLiteral("活动日志按天存放，超期目录在启动时自动删除"), page);
    m_monRetentionSpin = new QSpinBox(retCard);
    m_monRetentionSpin->setRange(1, 3650);
    m_monRetentionSpin->setSuffix(QStringLiteral(" 天"));
    m_monRetentionSpin->setValue(Settings::instance().monitorRetentionDays());
    m_monRetentionSpin->setMinimumWidth(130);
    retCard->setTrailingWidget(m_monRetentionSpin);
    paramGroup->addCard(retCard);

    // 日志位置文案随 Paths::monitorDir() 动态生成（P1-1 收口，不再硬编码路径；
    // 正斜杠形式，记事本/资源管理器均可识别）
    lay->addWidget(makeHint(QStringLiteral(
        "日志位置：%1/<日期>/（JSONL 文本，可用记事本打开）。\n"
        "监控启停开关即本页顶部开关。")
        .arg(Paths::monitorDir())));
    lay->addStretch();
    return page;
}

// 智能体页（T-108 M3 起 GAH 独立键区；T-120 模型 API 组移驻网页——config.json
// provider 节唯一真源，本页只留应用级控制与网页直达入口）
QWidget *SettingsDialog::buildSearchPage()
{
    auto *page = newPage(QStringLiteral("全盘秒搜"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    auto *searchGroup = new SettingCardGroup(QStringLiteral("全盘秒搜"), page);
    lay->addWidget(searchGroup);

    auto *statusCard = new SettingCard(
        QStringLiteral("索引状态"),
        QStringLiteral("索引进度与各卷文件数（同一状态行也显示在搜索框底部）"), page);
    auto *statusRow = new QWidget(statusCard);
    auto *statusLay = new QHBoxLayout(statusRow);
    statusLay->setContentsMargins(0, 0, 0, 0);
    statusLay->setSpacing(8);
    auto *engineStatusLabel = new QLabel(statusRow);
    engineStatusLabel->setObjectName("settingsHint");
    auto refreshEngineStatus = [this, engineStatusLabel] {
        if (m_services && m_services->searchEngineStatus)
            engineStatusLabel->setText(m_services->searchEngineStatus());
    };
    refreshEngineStatus();
    statusLay->addWidget(engineStatusLabel);
    auto *statusRefreshBtn = new QPushButton(QStringLiteral("刷新"), statusRow);
    connect(statusRefreshBtn, &QPushButton::clicked, statusRow, refreshEngineStatus);
    // 重建索引是分钟级后台操作：状态行 1s 轮询与搜索框底部的实时状态对齐
    //（引擎状态 = 进程内字符串读取，代价可忽略）
    auto *statusTimer = new QTimer(statusRow);
    connect(statusTimer, &QTimer::timeout, statusRow, refreshEngineStatus);
    statusTimer->start(1000);
    statusLay->addWidget(statusRefreshBtn);
    statusCard->setTrailingWidget(statusRow);
    searchGroup->addCard(statusCard);

    auto *rebuildCard = new SettingCard(
        QStringLiteral("重建索引"),
        QStringLiteral("清空全部快照并按当前盘位重新建立索引（兼容模式卷约 1~3 分钟，"
                       "后台进行不卡界面，期间搜索用部分就绪的索引）"),
        page);
    auto *rebuildBtn = new QPushButton(QStringLiteral("重建索引"), rebuildCard);
    connect(rebuildBtn, &QPushButton::clicked, page,
            [this, refreshEngineStatus] {
                if (m_services && m_services->searchEngineRebuild)
                    m_services->searchEngineRebuild();
                refreshEngineStatus();
            });
    rebuildCard->setTrailingWidget(rebuildBtn);
    searchGroup->addCard(rebuildCard);

    auto *dirCard = new SettingCard(
        QStringLiteral("索引快照目录"),
        QStringLiteral("快照文件（每卷一个 .idx）的落盘位置；磁盘紧张时可手动清理，"
                       "下次启动自动重建"),
        page);
    auto *dirBtn = new QPushButton(QStringLiteral("打开文件夹"), dirCard);
    connect(dirBtn, &QPushButton::clicked, page, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(Paths::searchIndexDir()));
    });
    dirCard->setTrailingWidget(dirBtn);
    searchGroup->addCard(dirCard);

    lay->addStretch();
    return page;
}

QWidget *SettingsDialog::buildGoodyPage()
{
    auto *page = newPage(QStringLiteral("GAH智能体"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    // ---- 智能体设置（网页）跳转卡（T-120）：模型 API / 生成参数 / 提示词 /
    // MCP 全部在网页「智能体设置」配置（侧车内热生效，免重启）----
    auto *webGroup = new SettingCardGroup(QStringLiteral("GAH 管家"), page);
    lay->addWidget(webGroup);

    auto *webCard = new SettingCard(
        QStringLiteral("设置界面"),
        QStringLiteral("现位于 GAH 管家网页「智能体设置」：接口格式 / Base URL / "
                       "API Key / 模型 / 思考强度 / 上下文上限 / 提示词 / MCP "
                       "模块与自定义 server——保存后热生效；翻译与划词共用此配置"), page);
    auto *openWebBtn = new QPushButton(QStringLiteral("打开网页设置"), webCard);
    openWebBtn->setToolTip(QStringLiteral("打开 GAH 管家网页并直达「智能体设置」栏目"));
    connect(openWebBtn, &QPushButton::clicked, webCard, [this] {
        if (m_services && m_services->gahOpenView)
            m_services->gahOpenView(QStringLiteral("agent"));
    });
    webCard->setTrailingWidget(openWebBtn);
    webGroup->addCard(webCard);


    // 总开关（自有持久化路径不经 commitSettings，与 DSH 常驻开关同款）：
    // 开=启看门狗并立即保活一拍；关=停看门狗并收口侧车
    auto *gahKeepCard = new SettingCard(
        QStringLiteral("GAH 管家随 GoodyBox 常驻"),
        QStringLiteral("自研 always-on 智能体：事件唤醒工作，启动即后台拉起、"
                       "每分钟检查自动拉回；模型与 API Key 经下方「设置界面」的网页配置。关闭即停看门狗并退出侧车"), page);
    m_gahKeepAliveSwitch = new ToggleSwitch(gahKeepCard);
    m_gahKeepAliveSwitch->setChecked(Settings::instance().gahKeepAlive());
    connect(m_gahKeepAliveSwitch, &QAbstractButton::toggled, this, [this](bool on) {
        Settings::instance().setGahKeepAlive(on);
        if (m_services && m_services->gahSetKeepAlive)
            m_services->gahSetKeepAlive(on);
    });
    gahKeepCard->setTrailingWidget(m_gahKeepAliveSwitch);
    webGroup->addCard(gahKeepCard);

    // 运行状态行（搜索页索引状态同型：进程内枚举拼装字符串，1s 轮询代价可忽略）
    auto *gahStatusCard = new SettingCard(
        QStringLiteral("运行状态"),
        QStringLiteral("侧车进程与网关握手状态"), page);
    auto *gahStatusLabel = new QLabel(gahStatusCard);
    gahStatusLabel->setObjectName("settingsHint");
    auto refreshGahStatus = [this, gahStatusLabel] {
        if (m_services && m_services->gahEngineStatus)
            gahStatusLabel->setText(m_services->gahEngineStatus());
    };
    refreshGahStatus();
    auto *gahStatusTimer = new QTimer(gahStatusCard);
    connect(gahStatusTimer, &QTimer::timeout, gahStatusCard, refreshGahStatus);
    gahStatusTimer->start(1000);
    gahStatusCard->setTrailingWidget(gahStatusLabel);
    webGroup->addCard(gahStatusCard);

    lay->addWidget(makeHint(QStringLiteral(
        "GAH 管家与 GoodyBox 同源运行：关闭管家窗口只是回到托盘，定时任务"
        "与在途回答不会中断。归纳+待办（每 2 小时）与月报探查（每晚）两件套"
        "已由 GoodyBox 定时器接管（DSH 已退役）。")));
    lay->addStretch();
    return page;
}

// 待办云同步页（T-130）：自有持久化不经 commitSettings——控件变更即写 ini
// 并经 notifySettingsChanged 广播（SyncModule 在 settingsChanged 上启停）。
// 密码只作登录提交，不落盘；登录 token 由 SyncModule 写 ini
// 待办云同步页（T-130/T-132 重做）：设置页只留正常设置项——同步开关、
// 服务器地址、CA 证书；账号走「登录/注册/修改密码」三个独立弹窗（用户
// 批注「登录和注册应该是两个弹窗才对」），账号卡按登录态分派按钮（用户
// 批注 2026-12-11：已登录只显示修改密码/退出登录，未登录只显示登录/
// 注册）。登录提示只在「用户开启同步＋需要同步＋发现未登录」时出现——
// 即本页开关打开瞬间与 401 登录失效两处，其余场景一律静默（启动/探针
// 对账经 reconcile 门控静默返回，永不弹窗）。自有持久化不经
// commitSettings——控件变更即写 ini 并经 notifySettingsChanged 广播
// （SyncModule 在广播上启停）
QWidget *SettingsDialog::buildSyncPage()
{
    auto *page = newPage(QStringLiteral("同步"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);
    Settings &s = Settings::instance();

    // ---- 服务器与开关 ----
    auto *serverGroup = new SettingCardGroup(QStringLiteral("服务器"), page);
    lay->addWidget(serverGroup);

    auto *enableCard = new SettingCard(
        QStringLiteral("开启待办云同步"),
        QStringLiteral("桌面待办与云端双向同步：启动后拉取一次，本地变更约 3 秒"
                       "后推送，服务端有变更秒级唤醒对账；离线静默重试不打扰。"
                       "关闭后行为与无此功能时一致"), page);
    m_syncEnabledSwitch = new ToggleSwitch(enableCard);
    { // 程序性置位不发信号：QSignalBlocker 挡掉构造期 toggled(true)，否则
      // 开页即误触「开启同步未登录」弹窗（QSignalBlocker 析构自动解封）
        const QSignalBlocker blocker(m_syncEnabledSwitch);
        m_syncEnabledSwitch->setChecked(s.syncEnabled());
    }
    enableCard->setTrailingWidget(m_syncEnabledSwitch);
    serverGroup->addCard(enableCard);

    auto *serverCard = new SettingCard(
        QStringLiteral("服务器地址"),
        QStringLiteral("如 https://123.45.67.89（自建 CA 证书签发的服务器）；"
                       "本地联调可用 http://127.0.0.1:端口"), page);
    m_syncServerEdit = new QLineEdit(serverCard);
    m_syncServerEdit->setPlaceholderText(QStringLiteral("https://服务器IP"));
    m_syncServerEdit->setFixedWidth(220);
    m_syncServerEdit->setText(s.syncServerUrl());
    // 地址就地校验（D4）：非 http(s) 开头的值不落盘——坏地址混进 ini 要到
    // https 请求失败才暴露，难排查。沿用改键失败先例的机制：就地提示行 +
    // 语义色（失败 errText 红字，正常/中性 textTertiary 灰档）
    const QString serverHintText = QStringLiteral(
        "地址需以 http:// 或 https:// 开头（如 https://123.45.67.89）；留空为清除。");
    auto *serverHint = makeHint(serverHintText);
    const auto setServerHint = [serverHint, serverHintText](const QString &failMsg) {
        const FluentTokens t = fluentTheme(uiColorSchemeDark());
        serverHint->setText(failMsg.isEmpty() ? serverHintText : failMsg);
        serverHint->setStyleSheet(
            QStringLiteral("color: %1;").arg(failMsg.isEmpty() ? t.textTertiary
                                                               : t.errText));
    };
    connect(m_syncServerEdit, &QLineEdit::editingFinished, this, [this, setServerHint] {
        const QString url = m_syncServerEdit->text().trimmed();
        // 空串 = 清除地址（沿用现状，合法）；其余必须 http:// 或 https:// 开头
        if (!url.isEmpty() && !url.startsWith(QStringLiteral("http://"))
            && !url.startsWith(QStringLiteral("https://"))) {
            setServerHint(QStringLiteral("未保存：地址需以 http:// 或 https:// 开头"
                                         "（如 https://123.45.67.89）"));
            return;
        }
        Settings::instance().setSyncServerUrl(url);
        setServerHint(QString());
        if (m_services)
            m_services->notifySettingsChanged();
    });
    serverCard->setTrailingWidget(m_syncServerEdit);
    serverGroup->addCard(serverCard);
    lay->addWidget(serverHint);

    auto *caCard = new SettingCard(
        QStringLiteral("CA 证书（TLS 钉扎）"),
        QStringLiteral("自建 CA 证书文件（PEM）；留空 = 默认数据目录 sync\\ca.crt。"
                       "https 请求只信此 CA 签发的服务器证书"), page);
    m_syncCaEdit = new QLineEdit(caCard);
    m_syncCaEdit->setPlaceholderText(QStringLiteral("数据目录 sync\\ca.crt"));
    m_syncCaEdit->setFixedWidth(220);
    m_syncCaEdit->setText(s.syncCaCertPath());
    connect(m_syncCaEdit, &QLineEdit::editingFinished, this, [this] {
        Settings::instance().setSyncCaCertPath(m_syncCaEdit->text().trimmed());
        if (m_services)
            m_services->notifySettingsChanged();
    });
    auto *caBrowse = new QPushButton(QStringLiteral("浏览…"), caCard);
    connect(caBrowse, &QPushButton::clicked, this, [this] {
        const QString file = QFileDialog::getOpenFileName(
            this, QStringLiteral("选择 CA 证书"), QString(),
            QStringLiteral("证书 (*.pem *.crt *.cer)"));
        if (!file.isEmpty()) {
            m_syncCaEdit->setText(file);
            Settings::instance().setSyncCaCertPath(file);
            if (m_services)
                m_services->notifySettingsChanged();
        }
    });
    auto *caRow = new QWidget(caCard);
    auto *caLay = new QHBoxLayout(caRow);
    caLay->setContentsMargins(0, 0, 0, 0);
    caLay->setSpacing(8);
    caLay->addWidget(m_syncCaEdit, 1);
    caLay->addWidget(caBrowse);
    caCard->setTrailingWidget(caRow);
    serverGroup->addCard(caCard);

    // ---- 账号（登录态分派按钮 + 三弹窗入口，T-132 重做 + 批注 2026-12-11）----
    auto *accountGroup = new SettingCardGroup(QStringLiteral("账号"), page);
    lay->addWidget(accountGroup);

    auto *accountCard = new SettingCard(
        QStringLiteral("账号"),
        QStringLiteral("登录后待办自动双向同步；密码不落盘，token 只存本机 ini"),
        page);
    auto *loginBtn = new QPushButton(QStringLiteral("登录…"), accountCard);
    auto *registerBtn = new QPushButton(QStringLiteral("注册…"), accountCard);
    auto *passwordBtn = new QPushButton(QStringLiteral("修改密码…"), accountCard);
    auto *logoutBtn = new QPushButton(QStringLiteral("退出登录"), accountCard);
    m_syncAccountLabel = new QLabel(accountCard);
    m_syncAccountLabel->setObjectName("settingsHint");
    // 登录态分派按钮（用户批注 2026-12-11）：已登录只显示「修改密码/退出
    // 登录」，未登录只显示「登录/注册」。每秒状态拍与各登录态变更点（登录/
    // 注册成功、退出、401 清凭据）都经本函数刷新，按钮随 token 有无翻转
    const auto refreshAccount = [this, loginBtn, registerBtn, passwordBtn,
                                 logoutBtn] {
        const Settings &st = Settings::instance();
        const bool logged = !st.syncToken().isEmpty();
        m_syncAccountLabel->setText(logged ? QStringLiteral("已登录：%1")
                                                 .arg(st.syncUsername())
                                           : QStringLiteral("未登录"));
        loginBtn->setVisible(!logged);
        registerBtn->setVisible(!logged);
        passwordBtn->setVisible(logged);
        logoutBtn->setVisible(logged);
    };
    refreshAccount();
    // 登录成功统一动作：刷新账号卡 + 广播（token 就位，模块起跑/长轮询挂单）。
    // 服务器地址一并回读：登录/注册窗就地可改地址且已写 ini（SyncAccountDialogs
    // 四处 setSyncServerUrl），本页字段只在构造时装填一次，不回读则停留 placeholder；
    // 不放 refreshAccount——它挂每秒状态拍，会砸掉用户正在输入的内容
    const auto afterAuth = [this, refreshAccount] {
        refreshAccount();
        m_syncServerEdit->setText(Settings::instance().syncServerUrl());
        if (m_services)
            m_services->notifySettingsChanged();
    };
    // 同步开关（连接点在账号卡之后：开启即检登录态——需求批注 2026-12-10
    // 「开启同步后检查用户是否登录，未登录则弹窗提示登录或注册」，静默不
    // 同步是无感坏状态）。登录窗带「去注册」链位，两路都通；用户取消则保
    // 持开启、状态行提示未登录，账号卡登录入口兜底
    connect(m_syncEnabledSwitch, &QAbstractButton::toggled, this,
            [this, afterAuth](bool on) {
                Settings::instance().setSyncEnabled(on);
                if (m_services)
                    m_services->notifySettingsChanged(); // 模块在广播上启停
                if (on && Settings::instance().syncToken().isEmpty()
                    && runSyncAccountFlow(m_services, this))
                    afterAuth();
            });
    // 登录/注册按钮走同一弹窗流（互切循环：两窗底部「去注册/去登录」链位
    // 随行用户名与服务器地址），成功即 afterAuth 刷新账号卡 + 广播
    connect(loginBtn, &QPushButton::clicked, accountCard, [this, afterAuth] {
        if (runSyncAccountFlow(m_services, this))
            afterAuth();
    });
    connect(registerBtn, &QPushButton::clicked, accountCard, [this, afterAuth] {
        if (runSyncAccountFlow(m_services, this, true))
            afterAuth();
    });
    connect(passwordBtn, &QPushButton::clicked, accountCard, [this] {
        if (!m_services || !m_services->syncChangePassword)
            return;
        if (Settings::instance().syncToken().isEmpty()) {
            m_syncAccountLabel->setText(QStringLiteral("未登录（先登录再改密码）"));
            return;
        }
        SyncPasswordDialog dlg(m_services, this);
        dlg.exec();
    });
    connect(logoutBtn, &QPushButton::clicked, accountCard, [this, refreshAccount] {
        if (!m_services || !m_services->syncLogout)
            return;
        m_services->syncLogout([this, refreshAccount](const QString &) {
            refreshAccount();
            if (m_services)
                m_services->notifySettingsChanged();
        });
    });
    auto *accountRow = new QWidget(accountCard);
    auto *accountLay = new QHBoxLayout(accountRow);
    accountLay->setContentsMargins(0, 0, 0, 0);
    accountLay->setSpacing(8);
    accountLay->addWidget(m_syncAccountLabel, 1);
    accountLay->addWidget(loginBtn);
    accountLay->addWidget(registerBtn);
    accountLay->addWidget(passwordBtn);
    accountLay->addWidget(logoutBtn);
    accountCard->setTrailingWidget(accountRow);
    accountGroup->addCard(accountCard);

    // ---- 端到端加密（E2EE，独立口令 PBKDF2 + AES-256-GCM + DPAPI）----
    auto *e2eeCard = new SettingCard(
        QStringLiteral("端到端加密（E2EE）"),
        QStringLiteral("独立加密口令与登录密码分离，云端盲存密文；同样加密手机远程派活指令与回信"),
        page);
    auto *e2eeLabel = new QLabel(e2eeCard);
    e2eeLabel->setObjectName("settingsHint");
    auto refreshE2ee = [this, e2eeLabel] {
        const bool on = (m_services && m_services->syncE2eeEnabled)
                            ? m_services->syncE2eeEnabled()
                            : !Settings::instance().syncE2eeKeyDpapi().isEmpty();
        e2eeLabel->setText(on ? QStringLiteral("🔒 已开启（本机 DPAPI 保护）")
                              : QStringLiteral("未开启（云端明文存储）"));
    };
    refreshE2ee();
    auto *e2eeSetBtn = new QPushButton(QStringLiteral("设置加密口令…"), e2eeCard);
    auto *e2eeClearBtn = new QPushButton(QStringLiteral("清除"), e2eeCard);
    connect(e2eeSetBtn, &QPushButton::clicked, e2eeCard, [this, refreshE2ee] {
        if (!m_services || !m_services->syncSetE2eePassphrase)
            return;
        bool ok = false;
        const QString pass = QInputDialog::getText(
            this, QStringLiteral("设置同步加密口令（E2EE）"),
            QStringLiteral("请输入独立加密口令（至少 6 位，手机端需输入相同口令才能解密）："),
            QLineEdit::Password, QString(), &ok);
        if (!ok)
            return;
        if (pass.trimmed().size() < 6) {
            QMessageBox::warning(this, QStringLiteral("口令过短"),
                                 QStringLiteral("同步加密口令至少需要 6 个字符。"));
            return;
        }
        if (!m_services->syncSetE2eePassphrase(pass)) {
            QMessageBox::warning(this, QStringLiteral("设置失败"),
                                 QStringLiteral("密钥派生或 DPAPI 封装失败。"));
            return;
        }
        refreshE2ee();
        QMessageBox::information(
            this, QStringLiteral("端到端加密已开启"),
            QStringLiteral("已通过 Windows DPAPI 安全缓存加密密钥，并已触发全量加密同步。"));
    });
    connect(e2eeClearBtn, &QPushButton::clicked, e2eeCard, [this, refreshE2ee] {
        if (!m_services || !m_services->syncSetE2eePassphrase)
            return;
        m_services->syncSetE2eePassphrase(QString());
        refreshE2ee();
    });
    auto *e2eeRow = new QWidget(e2eeCard);
    auto *e2eeLay = new QHBoxLayout(e2eeRow);
    e2eeLay->setContentsMargins(0, 0, 0, 0);
    e2eeLay->setSpacing(8);
    e2eeLay->addWidget(e2eeLabel, 1);
    e2eeLay->addWidget(e2eeSetBtn);
    e2eeLay->addWidget(e2eeClearBtn);
    e2eeCard->setTrailingWidget(e2eeRow);
    accountGroup->addCard(e2eeCard);

    // ---- 状态 ----
    auto *statusGroup = new SettingCardGroup(QStringLiteral("状态"), page);
    lay->addWidget(statusGroup);

    auto *statusCard = new SettingCard(
        QStringLiteral("同步状态"),
        QStringLiteral("上次同步 / 游标 / 待推条数；失败原因就地显示"), page);
    m_syncStatusLabel = new QLabel(statusCard);
    m_syncStatusLabel->setObjectName("settingsHint");
    if (m_services && m_services->syncStatusLine)
        m_syncStatusLabel->setText(m_services->syncStatusLine());
    auto *statusTimer = new QTimer(statusCard);
    connect(statusTimer, &QTimer::timeout, statusCard, [this, refreshAccount] {
        refreshAccount(); // 登录态可能被 401 清凭据（登录失效）——同拍刷新
        if (m_syncStatusLabel && m_services && m_services->syncStatusLine)
            m_syncStatusLabel->setText(m_services->syncStatusLine());
    });
    statusTimer->start(1000);
    auto *syncNowBtn = new QPushButton(QStringLiteral("立即同步"), statusCard);
    connect(syncNowBtn, &QPushButton::clicked, statusCard, [this] {
        if (m_services && m_services->syncNow)
            m_services->syncNow();
    });
    auto *statusRow = new QWidget(statusCard);
    auto *statusLay = new QHBoxLayout(statusRow);
    statusLay->setContentsMargins(0, 0, 0, 0);
    statusLay->setSpacing(8);
    statusLay->addWidget(m_syncStatusLabel, 1);
    statusLay->addWidget(syncNowBtn);
    statusCard->setTrailingWidget(statusRow);
    statusGroup->addCard(statusCard);

    lay->addWidget(makeHint(QStringLiteral(
        "同步口径：ai 标记条目（agent 自管）不出桌面；提醒已弹标记是本机本地态，"
        "不参与同步。冲突按条目「新者胜」（有同步基线后），首次登录以服务端"
        "为准收编本地数据。")));
    lay->addStretch();
    return page;
}

// 桌面日历页：读 CalendarSettings JSON。显示开关即时生效（load→改→save
// 保留未暴露字段，经 calendarApplySettings 通知宿主）；四个功能按钮经
// AppServices 其余四槽位即时生效
QWidget *SettingsDialog::buildCalendarPage()
{
    auto *page = newPage(QStringLiteral("桌面日历"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    // 桌面日历本体（注入式贴壁纸日历）上只有翻页与「调整位置和大小」按钮
    //（需要即时可视反馈），其余开关与功能入口全部收编到本页
    const CalendarSettings cal = CalendarSettings::load();

    // ---- 显示内容 ----
    auto *displayGroup = new SettingCardGroup(QStringLiteral("显示内容"), page);
    lay->addWidget(displayGroup);

    auto *lunarCard = new SettingCard(QStringLiteral("显示农历 / 节气 / 节日"), QString(), page);
    m_calLunarSwitch = new ToggleSwitch(lunarCard);
    m_calLunarSwitch->setChecked(cal.showLunar);
    lunarCard->setTrailingWidget(m_calLunarSwitch);
    displayGroup->addCard(lunarCard);

    auto *weekCard = new SettingCard(QStringLiteral("显示周数"), QString(), page);
    m_calWeekNumSwitch = new ToggleSwitch(weekCard);
    m_calWeekNumSwitch->setChecked(cal.showWeekNumbers);
    weekCard->setTrailingWidget(m_calWeekNumSwitch);
    displayGroup->addCard(weekCard);

    auto *eventsCard = new SettingCard(QStringLiteral("显示日程内容"), QString(), page);
    m_calEventsSwitch = new ToggleSwitch(eventsCard);
    m_calEventsSwitch->setChecked(cal.showEvents);
    eventsCard->setTrailingWidget(m_calEventsSwitch);
    displayGroup->addCard(eventsCard);


    auto *listCard = new SettingCard(QStringLiteral("显示日历清单"),
                                     QStringLiteral("取消勾选即从桌面隐藏日历"), page);
    m_calListSwitch = new ToggleSwitch(listCard);
    m_calListSwitch->setChecked(!cal.hidden);
    listCard->setTrailingWidget(m_calListSwitch);
    displayGroup->addCard(listCard);

    auto *fontCard = new SettingCard(QStringLiteral("字体大小"),
                                     QStringLiteral("70%–160%，步进 5%"), page);
    m_calFontSpin = new QSpinBox(fontCard);
    m_calFontSpin->setRange(70, 160);
    m_calFontSpin->setSingleStep(5);
    // cal.fontScale 可能来自手改 JSON（CalendarSettings::fromJson 不钳制范围），
    // 此处 clamp 与消费端 CalendarRenderer.cpp:120 clamp 构成双重保险
    m_calFontSpin->setValue(std::clamp(cal.fontScale, 70, 160));
    m_calFontSpin->setMinimumWidth(130);
    m_calFontSpin->setSuffix(QStringLiteral("%"));
    fontCard->setTrailingWidget(m_calFontSpin);
    displayGroup->addCard(fontCard);

    // ---- 外观（T-103）：配色方案 + 底板透明度，即时生效（落盘后经能力槽
    // 通知面板 reloadSettings 重绘） ----
    // T-137：配色方向下拉已迁往「通用」外观组（全局生效），本组只留日历
    // 专属的底板不透明度
    auto *appearanceGroup = new SettingCardGroup(QStringLiteral("外观"), page);
    lay->addWidget(appearanceGroup);

    auto *opacityCard = new SettingCard(
        QStringLiteral("底板不透明度"),
        QStringLiteral("20%–100%；只作用于底板，文字始终清晰"), page);
    auto *opacityRow = new QWidget(opacityCard);
    auto *opacityLay = new QHBoxLayout(opacityRow);
    opacityLay->setContentsMargins(0, 0, 0, 0);
    opacityLay->setSpacing(8);
    m_calOpacitySlider = new QSlider(Qt::Horizontal, opacityRow);
    m_calOpacitySlider->setRange(20, 100);
    m_calOpacitySlider->setPageStep(5);
    m_calOpacitySlider->setValue(std::clamp(cal.appearanceOpacity, 20, 100));
    m_calOpacitySlider->setMinimumWidth(190);
    m_calOpacityLabel = new QLabel(
        QStringLiteral("%1%").arg(m_calOpacitySlider->value()), opacityRow);
    m_calOpacityLabel->setMinimumWidth(44);
    opacityLay->addWidget(m_calOpacitySlider);
    opacityLay->addWidget(m_calOpacityLabel);
    opacityCard->setTrailingWidget(opacityRow);
    connect(m_calOpacitySlider, &QSlider::valueChanged, this,
            [this](int v) { m_calOpacityLabel->setText(QStringLiteral("%1%").arg(v)); });
    appearanceGroup->addCard(opacityCard);

    // ---- 代办提醒（T-088）：全局默认提前量；单条可经代办面板/AGENT 覆盖 ----
    auto *remindGroup = new SettingCardGroup(QStringLiteral("代办提醒"), page);
    lay->addWidget(remindGroup);
    auto *remindCard = new SettingCard(
        QStringLiteral("默认提前提醒"),
        QStringLiteral("双击日历格子添加代办；带时间的代办到期前弹窗提醒，"
                       "0 = 不提醒（单条可在代办面板单独设置）"), page);
    m_calRemindSpin = new QSpinBox(remindCard);
    m_calRemindSpin->setRange(0, 720); // 上限 12h（TodoScheduler::kMaxLeadMinutes 同口径）
    m_calRemindSpin->setSingleStep(5);
    m_calRemindSpin->setValue(std::clamp(cal.remindLeadMinutes, 0, 720));
    m_calRemindSpin->setMinimumWidth(130);
    m_calRemindSpin->setSuffix(QStringLiteral(" 分钟"));
    remindCard->setTrailingWidget(m_calRemindSpin);
    remindGroup->addCard(remindCard);

    // ---- 功能入口（即时生效） ----
    auto *actionGroup = new SettingCardGroup(QStringLiteral("功能入口"), page);
    lay->addWidget(actionGroup);

    // T-069b 菜单精简：桌面日历总开关（原托盘「停用桌面日历」，桌面表面
    // duty 语义，即时槽调用不经 commitSettings；停用态重启不记忆——与原
    // 托盘行为一致）
    auto *dutyCard = new SettingCard(
        QStringLiteral("启用桌面日历"),
        QStringLiteral("停用即整体撤下桌面日历（壁纸注入暂停）；与「显示日历清单」"
                       "开关独立——清单开关只在日历继续显示时生效"), page);
    m_calDutySwitch = new ToggleSwitch(dutyCard);
    m_calDutySwitch->setChecked(
        !(m_services && m_services->calendarDutyStopped && m_services->calendarDutyStopped()));
    connect(m_calDutySwitch, &QAbstractButton::toggled, this, [this](bool enable) {
        if (m_services && m_services->calendarSetDuty)
            m_services->calendarSetDuty(enable);
    });
    dutyCard->setTrailingWidget(m_calDutySwitch);
    actionGroup->addCard(dutyCard);

    auto *adjustCard = new SettingCard(
        QStringLiteral("调整桌面日历位置和大小"),
        QStringLiteral("进入调整模式：拖动虚线框定位，✓ 确认 / ✕ 取消"), page);
    auto *adjustBtn = new QPushButton(QStringLiteral("开始调整"), adjustCard);
    connect(adjustBtn, &QPushButton::clicked, this, [this] {
        if (m_services && m_services->calendarAdjust) {
            m_services->calendarAdjust();
            close(); // 调整模式全屏交互，设置对话框让路（与打开搜索等弹窗同理）
        }
    });
    adjustCard->setTrailingWidget(adjustBtn);
    actionGroup->addCard(adjustCard);

    // AppServices 四槽位为 std::function 成员（可能为空，单测/模块关停场景），
    // 单测场景 page 构建期 m_services 为空——槽位探活必须延迟到点击时
    auto makeAction = [this, page, actionGroup](const QString &title, const QString &desc,
                                                std::function<void(AppServices *)> invoke) {
        auto *card = new SettingCard(title, desc, page);
        auto *btn = new QPushButton(QStringLiteral("打开"), card);
        connect(btn, &QPushButton::clicked, this, [this, invoke] {
            if (!m_services)
                return;
            invoke(m_services);
        });
        card->setTrailingWidget(btn);
        actionGroup->addCard(card);
    };
    makeAction(QStringLiteral("内容搜索"), QStringLiteral("在全部日程中搜索文本"),
               [](AppServices *s) { if (s->calendarOpenSearch) s->calendarOpenSearch(); });
    makeAction(QStringLiteral("选择日期"), QStringLiteral("跳转到指定日期"),
               [](AppServices *s) { if (s->calendarPickDate) s->calendarPickDate(); });
    makeAction(QStringLiteral("导出日程"), QStringLiteral("把日程导出为文件"),
               [](AppServices *s) { if (s->calendarExportTasks) s->calendarExportTasks(); });
    makeAction(QStringLiteral("导入日程"), QStringLiteral("从文件导入日程"),
               [](AppServices *s) { if (s->calendarImportTasks) s->calendarImportTasks(); });

    // ---- 其他 ----
    auto *miscGroup = new SettingCardGroup(QStringLiteral("其他"), page);
    lay->addWidget(miscGroup);
    auto *guideCard = new SettingCard(QStringLiteral("显示首次使用提示"),
                                      QStringLiteral("调整位置入口气泡"), page);
    m_calGuideSwitch = new ToggleSwitch(guideCard);
    m_calGuideSwitch->setChecked(cal.showGuide);
    guideCard->setTrailingWidget(m_calGuideSwitch);
    miscGroup->addCard(guideCard);

    lay->addWidget(makeHint(QStringLiteral("数据目录：%1\n数据仅保存在本机，"
                                           "本页修改即时生效。")
                                .arg(CalendarSettings::dataDir())));
    lay->addStretch();
    return page;
}

// 领域输入 → 列表：中英文逗号、顿号、分号均可作分隔符，空白项丢弃
QStringList SettingsDialog::parseDomains() const
{
    QString raw = m_domainEdit->text();
    raw.replace(QRegularExpression("[，、;；]"), ",");
    QStringList domains;
    for (const QString &part : raw.split(',', Qt::SkipEmptyParts)) {
        const QString d = part.trimmed();
        if (!d.isEmpty())
            domains << d;
    }
    return domains;
}

// 术语输入 → 翻译对：每行 "原文=译文"，按第一个 = 切分（译文可含 =）；
// 无 = 或任一侧为空的行跳过
QList<QPair<QString, QString>> SettingsDialog::parseTerms() const
{
    QList<QPair<QString, QString>> terms;
    const QStringList lines = m_termsEdit->toPlainText().split('\n');
    for (const QString &line : lines) {
        const QString t = line.trimmed();
        if (t.isEmpty())
            continue;
        const int eq = t.indexOf('=');
        if (eq <= 0 || eq == t.size() - 1)
            continue;
        terms.append({t.left(eq).trimmed(), t.mid(eq + 1).trimmed()});
    }
    return terms;
}

// 按当前注册表状态刷新按钮文本：已加入 → 显示"取消开机启动"，未加入 → 显示"加入到开机启动"
void SettingsDialog::updateAutoStartButton()
{
    m_autoStart->setText(Settings::instance().autoStartEnabled()
                             ? "取消开机启动"
                             : "加入到开机启动");
}

// 主题应用（构造末尾与 colorSchemeChanged 时调用）：Fluent token 全量重设。
// 布局类声明（ID 选择器）+ 控件基线（类型选择器，经通用 QSS 片段生成器）
void SettingsDialog::applyTheme()
{
    const FluentTokens t = fluentTheme(uiColorSchemeDark());
    // 多参 .arg 单趟替换：占位符须从 %1 连续编号且与实参个数相等（Qt 按占位符
    // 名次取参，删占位符不同步删实参会让后面的配色整体错位，见 P-118）
    setStyleSheet(QStringLiteral(
                      "#settingsDialog { background: %1; }"
                      "#settingsNav { background: %1; border-right: 1px solid %2; }"
                      "#navTitle { color: %3; font-size: 20px; font-weight: 600;"
                      "  padding: 6px 8px 8px 8px; }"
                      "QListWidget#settingsNavList { background: transparent; border: none;"
                      "  outline: 0; font-size: 14px; }"
                      // T-120 批二：选中指示唯一化——QSS 不再画选中底与静态左条
                      //（与 ElasticNavIndicator 叠成双高亮，用户反馈根修），选中
                      // 态只留文字加重；左缘弹性条由 ElasticNavIndicator 独家绘制。
                      // 全部 item 常挂透明 3px 左边框，选中切换无文本位移
                      "QListWidget#settingsNavList::item { color: %3;"
                      "  padding: 10px 14px 10px 11px; border-left: 3px solid transparent;"
                      "  border-radius: 6px; margin: 1px 6px; }"
                      "QListWidget#settingsNavList::item:hover { background: %4; }"
                      "QListWidget#settingsNavList::item:selected { background: transparent;"
                      "  border-left-color: transparent; color: %3; font-weight: 600; }"
                      "QStackedWidget#settingsPages { background: %1; }"
                      "QScrollArea#settingsPageScroll { background: %1; border: none; }"
                      "QWidget#settingsPage { background: %1; }"
                      "#settingsPageTitle { color: %3; font-size: 24px; font-weight: 600; }"
                      "#settingGroupTitle { color: %3; font-size: 14px; font-weight: 600;"
                      "  padding-left: 2px; }"
                      "QFrame#settingCardGroup { background: %5; border: 1px solid %6;"
                      "  border-radius: 12px; }"
                      "QWidget#settingCard { background: transparent; }"
                      "QWidget#settingCard:hover { background: %7; }"
                      "#settingCardTitle { color: %3; font-size: 14px; font-weight: 600;"
                      "  background: transparent; }"
                      // T-137：描述小字退役（改 ⓘ 悬停提示），#settingCardDesc
                      // 规则同步移除；QToolTip 全局随主题
                      "QToolTip { background: %5; color: %3; border: 1px solid %6;"
                      "  padding: 4px 8px; }")
                      .arg(t.bgBase, t.divider, t.textPrimary, t.bgSubtle,
                           t.bgCard, t.cardStroke, t.bgCardHover) +
                  QStringLiteral("QWidget#settingCardSeparator { background: %1; }"
                                 "#settingsHint { color: %2; font-size: 12px; }"
                                 "QToolButton { background: %3; border: 1px solid %4;"
                                 "  border-radius: 6px; padding: 4px 10px; color: %5; }"
                                 "QToolButton:hover { background: %6; }")
                      .arg(t.divider, t.textTertiary, t.ctrlBg, t.ctrlBorder,
                           t.textPrimary, t.ctrlHover) +
                  fluentInputQss(t) + fluentButtonQss(t) + fluentScrollBarQss(t));
    applyFluentWindowChrome(this, t.dark);
    // T-137：SettingCard 的 ⓘ 信息图标色随主题重设（描述小字退役后的新载体）
    const QColor infoColor{QColor(t.textSecondary)};
    for (SettingCard *card : findChildren<SettingCard *>())
        card->setInfoIconColor(infoColor);
}

} // namespace goodybox
