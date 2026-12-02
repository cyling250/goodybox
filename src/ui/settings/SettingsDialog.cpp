#include "SettingsDialog.h"
#include "HotkeyButton.h"
#include "SettingCard.h"
#include "ToggleSwitch.h"
#include "app/AppServices.h"
#include "core/calendar/CalendarSettings.h"
#include "core/calendar/CalendarTheme.h"
#include "core/hotkey/HotKeyNames.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "core/translation/ApiTester.h"
#include "ui/ThemeColors.h"
#include "ui/theming/FluentTheme.h"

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
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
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
    m_nav->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff); // 7 个固定分类永不需滚
    m_nav->addItem(QStringLiteral("通用"));
    m_nav->addItem(QStringLiteral("快捷键"));
    m_nav->addItem(QStringLiteral("截图与贴图"));
    m_nav->addItem(QStringLiteral("翻译"));
    m_nav->addItem(QStringLiteral("活动监控"));
    m_nav->addItem(QStringLiteral("智能体"));
    m_nav->addItem(QStringLiteral("桌面日历"));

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
    m_pages->addWidget(wrapInScroll(buildHotkeysPage()));
    m_pages->addWidget(wrapInScroll(buildCapturePage()));
    m_pages->addWidget(wrapInScroll(buildTranslatePage()));
    m_pages->addWidget(wrapInScroll(buildMonitorPage()));
    m_pages->addWidget(wrapInScroll(buildGoodyPage()));
    m_pages->addWidget(wrapInScroll(buildCalendarPage()));

    connect(m_nav, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    m_nav->setCurrentRow(0);

    navLayout->addWidget(m_nav, 1); // 吃满纵向：sizeHint 矮于 QSS 条目实际高，短了会出滚动条
    content->addWidget(navPanel);
    content->addWidget(m_pages, 1);
    rootLayout->addLayout(content, 1);

    // ---- 即时生效：控件变更 → commitSettings（连接置后，避开构建期
    // setCurrentIndex 等触发的多余提交；commitSettings 内另有控件齐套防御） ----
    const std::initializer_list<QWidget *> instantControls = {
        m_formatCombo, m_urlEdit, m_keyEdit, m_modelEdit, m_domainEdit, m_termsEdit,
        m_dirEdit, m_monEnabledSwitch, m_monOcrSwitch, m_monIdleSpin, m_monRetentionSpin,
        m_calLunarSwitch, m_calWeekNumSwitch, m_calEventsSwitch,
        m_calGuideSwitch, m_calListSwitch, m_calFontSpin, m_calRemindSpin,
        m_calThemeCombo, m_calOpacitySlider,
    };
    for (QWidget *w : instantControls)
        connectInstant(w);

    applyTheme();
}

void SettingsDialog::openCalendarPage()
{
    m_nav->setCurrentRow(m_nav->count() - 1); // 桌面日历页固定在导航末位
}

// 关闭前冲刷：文本防抖窗口期内关窗（Esc/标题栏 ✕）不丢最后一次编辑
void SettingsDialog::done(int r)
{
    flushPendingCommit();
    QDialog::done(r);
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
    if (!m_formatCombo || !m_calFontSpin || !m_calRemindSpin || !m_calThemeCombo
        || !m_calOpacitySlider)
        return;

    Settings &s = Settings::instance();
    s.beginBatch(); // T-071：~20 个 setter 合并为一次整 INI 落盘（endBatch 收口）
    s.setApiFormat(m_formatCombo->currentData().toString());
    s.setApiBaseUrl(m_urlEdit->text().trimmed());
    s.setApiKey(m_keyEdit->text().trimmed());
    s.setApiModel(m_modelEdit->text().trimmed());
    s.setTranslateDomains(parseDomains());
    s.setTranslateTerms(parseTerms());
    s.setPinSaveDir(m_dirEdit->text().trimmed());
    s.setMonitorEnabled(m_monEnabledSwitch->isChecked());
    s.setMonitorOcrSnapshot(m_monOcrSwitch->isChecked());
    s.setMonitorIdleThresholdSec(m_monIdleSpin->value());
    s.setMonitorRetentionDays(m_monRetentionSpin->value());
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
    if (m_services && m_services->calendarApplySettings)
        m_services->calendarApplySettings();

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
    {"dsh", "唤起 DeepSeek Harness", "打开网页版 DeepSeek Harness", 0x47, 0x0002, // Ctrl+G
     [] { return Settings::instance().dshHotKeyVk(); },
     [] { return Settings::instance().dshHotKeyModifiers(); },
     [](quint32 vk, quint32 mods) { Settings::instance().setDshHotKey(vk, mods); }},
    {"search", "全盘文件秒搜", "唤起全盘文件名搜索迷你框", 0x51, 0x0002, // Ctrl+Q
     [] { return Settings::instance().searchHotKeyVk(); },
     [] { return Settings::instance().searchHotKeyModifiers(); },
     [](quint32 vk, quint32 mods) { Settings::instance().setSearchHotKey(vk, mods); }},
};
} // namespace

// 通用页：应用简介 + 开机启动开关。开关即点即写注册表（HKCU Run），
// 不经 commitSettings（自有持久化路径），文案按钮自翻转
QWidget *SettingsDialog::buildGeneralPage()
{
    auto *page = newPage(QStringLiteral("通用"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    auto *group = new SettingCardGroup(QStringLiteral("应用"), page);
    lay->addWidget(group);

    group->addCard(new SettingCard(
        QStringLiteral("GoodyBox"),
        QStringLiteral("Windows 全局智能管家工具箱——区域截图 · 贴图 · 划词翻译 · "
                       "全盘秒搜（键位见「快捷键」页）"),
        page));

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

    // ---- 收纳盒（T-069b 菜单精简：托盘「收纳盒管理/隐藏收纳盒」的等价入口） ----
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

QWidget *SettingsDialog::buildHotkeysPage()
{
    auto *page = newPage(QStringLiteral("快捷键"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    auto *group = new SettingCardGroup(QStringLiteral("全局快捷键"), page);
    lay->addWidget(group);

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
                    const FluentTokens t = fluentTheme(systemSchemeDark());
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
        group->addCard(card);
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
        const FluentTokens t = fluentTheme(systemSchemeDark());
        m_hotkeyStatus->setText(failed.isEmpty()
                                    ? QStringLiteral("已恢复默认键位")
                                    : QStringLiteral("部分失败：%1").arg(failed.join(QStringLiteral("；"))));
        m_hotkeyStatus->setStyleSheet(
            QStringLiteral("color: %1;").arg(failed.isEmpty() ? t.textTertiary : t.errText));
    });
    resetCard->setTrailingWidget(resetBtn);
    group->addCard(resetCard);

    // ---- 全盘秒搜（T-097：入口仅 Ctrl+Q 热键——托盘项已撤，设置收口在此） ----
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

    m_hotkeyStatus = makeHint(QStringLiteral(
        "点击键位按钮后按下新组合即生效；Esc 取消录入；冲突会被拒绝并回滚原键位。"));
    lay->addWidget(m_hotkeyStatus);
    lay->addStretch();
    return page;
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

// 翻译页：API 卡片组 + 测试连接（用当前值发真实请求）+ 领域/术语表注入项。
// 切换格式仅改 Base URL 占位提示
QWidget *SettingsDialog::buildTranslatePage()
{
    auto *page = newPage(QStringLiteral("翻译"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    // ---- 大模型 API（全局唯一：翻译/划词/截图翻译共用一份，T-096） ----
    auto *apiGroup = new SettingCardGroup(QStringLiteral("大模型 API（全局唯一）"), page);
    lay->addWidget(apiGroup);

    auto *formatCard = new SettingCard(
        QStringLiteral("接口格式"),
        QStringLiteral("OpenAI 兼容（DeepSeek / Ollama 等）或 Anthropic（Claude / "
                       "DeepSeek 兼容端点）"), page);
    m_formatCombo = new QComboBox(formatCard);
    m_formatCombo->addItem(QStringLiteral("OpenAI 兼容"),
                           QStringLiteral("openai"));
    m_formatCombo->addItem(QStringLiteral("Anthropic"),
                           QStringLiteral("anthropic"));
    // T-062 修复: connect 原在 m_urlEdit 构造之前，setCurrentIndex 触发
    // currentIndexChanged 时 m_urlEdit 尚为 nullptr——构造/连接/设初值全部
    // 提前到 setCurrentIndex 前（改版后连接集中到构造末尾，本序约束仍在）
    m_urlEdit = new QLineEdit(Settings::instance().apiBaseUrl(), formatCard);
    m_urlEdit->setPlaceholderText("https://api.deepseek.com/v1");
    m_urlEdit->setMinimumWidth(300);
    // 切换格式时同步 Base URL 占位提示（Anthropic 端点挂在 …/anthropic 前缀下）
    connect(m_formatCombo, &QComboBox::currentIndexChanged, formatCard, [this](int index) {
        m_urlEdit->setPlaceholderText(index == 1
            ? QStringLiteral("https://api.deepseek.com/anthropic")
            : QStringLiteral("https://api.deepseek.com/v1"));
    });
    // apiFormat() 读侧已白名单归一（Settings.cpp），返回值恒在 combo 两项之内；
    // qMax(0,…) 仅为防御未来 findData 失配（如新增枚举忘同步 addItem）
    m_formatCombo->setCurrentIndex(qMax(0, m_formatCombo->findData(Settings::instance().apiFormat())));
    formatCard->setTrailingWidget(m_formatCombo);
    apiGroup->addCard(formatCard);

    auto *urlCard = new SettingCard(QStringLiteral("Base URL"),
                                    QStringLiteral("API 服务地址，含版本路径"), page);
    urlCard->setTrailingWidget(m_urlEdit);
    apiGroup->addCard(urlCard);

    auto *keyCard = new SettingCard(QStringLiteral("API Key"),
                                    QStringLiteral("全局唯一：翻译 / 划词 / 截图翻译 / GAH 智能体管家共用（默认 DeepSeek 官方端点）；只存本机 GoodyBox.ini，不入仓库"), page);
    m_keyEdit = new QLineEdit(Settings::instance().apiKey(), keyCard);
    m_keyEdit->setEchoMode(QLineEdit::Password);
    m_keyEdit->setPlaceholderText("sk-xxxxxxxxxxxxxxxx");
    m_keyEdit->setMinimumWidth(300);
    // 密码框看不见内容、粘贴错 Key 无法察觉（401 报错难排查），提供显示切换
    m_keyToggle = new QToolButton(keyCard);
    m_keyToggle->setText(QStringLiteral("显示"));
    m_keyToggle->setToolTip(QStringLiteral("显示/隐藏 API Key，便于核对是否粘贴正确"));
    connect(m_keyToggle, &QToolButton::clicked, keyCard, [this] {
        const bool show = m_keyEdit->echoMode() == QLineEdit::Password;
        m_keyEdit->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
        m_keyToggle->setText(show ? QStringLiteral("隐藏") : QStringLiteral("显示"));
    });
    auto *keyRow = new QWidget(keyCard);
    auto *keyLay = new QHBoxLayout(keyRow);
    keyLay->setContentsMargins(0, 0, 0, 0);
    keyLay->setSpacing(8);
    keyLay->addWidget(m_keyEdit);
    keyLay->addWidget(m_keyToggle);
    keyCard->setTrailingWidget(keyRow);
    apiGroup->addCard(keyCard);

    auto *modelCard = new SettingCard(QStringLiteral("模型"),
                                      QStringLiteral("如 deepseek-chat"), page);
    m_modelEdit = new QLineEdit(Settings::instance().apiModel(), modelCard);
    m_modelEdit->setPlaceholderText("deepseek-chat");
    m_modelEdit->setMinimumWidth(300);
    modelCard->setTrailingWidget(m_modelEdit);
    apiGroup->addCard(modelCard);

    auto *testCard = new SettingCard(
        QStringLiteral("测试连接"),
        QStringLiteral("用上方当前值按所选接口格式发一次真实翻译请求"), page);
    m_testBtn = new QPushButton(QStringLiteral("测试连接"), testCard);
    m_testBtn->setToolTip(QStringLiteral("用上方填写的接口格式 / Base URL / API Key / Model 发起一次真实翻译请求"));
    m_testStatus = new QLabel(testCard);
    m_tester = new ApiTester(testCard);
    connect(m_tester, &ApiTester::finished, testCard, [this](bool ok, const QString &message) {
        m_testBtn->setEnabled(true);
        m_testBtn->setText(QStringLiteral("测试连接"));
        m_testStatus->setText(ok ? QStringLiteral("✓ ") + message
                                 : QStringLiteral("✗ ") + message);
        // 成功/失败色取 Fluent token（改版前取旧 ThemeColors 语义色）
        const FluentTokens t = fluentTheme(systemSchemeDark());
        m_testStatus->setStyleSheet(QStringLiteral("color: %1;")
                                        .arg(ok ? t.successText : t.errText));
    });
    connect(m_testBtn, &QPushButton::clicked, testCard, [this] {
        if (m_tester->busy())
            return;
        m_testBtn->setEnabled(false);
        m_testBtn->setText(QStringLiteral("测试中…"));
        // 请求期间在结果位显示灰字中间态（textTertiary），按钮不再旁边纯空白；
        // 成功/失败回包（含 10 秒超时，ApiTester 全路径必发 finished）在上方
        // 处理器里更新为既有结果文案与语义色
        const FluentTokens t = fluentTheme(systemSchemeDark());
        m_testStatus->setText(QStringLiteral("连接中…"));
        m_testStatus->setStyleSheet(QStringLiteral("color: %1;").arg(t.textTertiary));
        m_tester->test(m_urlEdit->text(), m_keyEdit->text(), m_modelEdit->text(),
                       apiFormatFromSetting(m_formatCombo->currentData().toString()));
    });
    auto *testRow = new QWidget(testCard);
    auto *testLay = new QHBoxLayout(testRow);
    testLay->setContentsMargins(0, 0, 0, 0);
    testLay->setSpacing(8);
    testLay->addWidget(m_testBtn);
    testLay->addWidget(m_testStatus, 1);
    testCard->setTrailingWidget(testRow);
    apiGroup->addCard(testCard);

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
        QStringLiteral("全局键盘钩子拿不到输入法的上屏中文，只记得到拼音。开启后"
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

// 智能体页（T-108 整页重写）：GAH 管家为主键区（自研侧车 gah/——总开关与
// 运行状态行；模型与 API Key 统一跟随「翻译」页配置，用户决议「翻译=GAH
// 同源」，故本页无凭据项）；传统 DSH 管线（三件套还在役）收纳为过渡子区
// 块，M3 退役决策后整组摘除
QWidget *SettingsDialog::buildGoodyPage()
{
    auto *page = newPage(QStringLiteral("智能体"));
    auto *lay = qobject_cast<QVBoxLayout *>(page->layout());
    Q_ASSERT(lay);

    // ---- GAH 管家（主）----
    auto *gahGroup = new SettingCardGroup(QStringLiteral("GAH 管家（自研侧车）"), page);
    lay->addWidget(gahGroup);

    // 总开关（自有持久化路径不经 commitSettings，与 DSH 常驻开关同款）：
    // 开=启看门狗并立即保活一拍；关=停看门狗并收口侧车
    auto *gahKeepCard = new SettingCard(
        QStringLiteral("GAH 管家随 GoodyBox 常驻"),
        QStringLiteral("自研 always-on 智能体：事件唤醒工作，启动即后台拉起、"
                       "每分钟检查自动拉回；模型与 API Key 统一跟随「翻译」页"
                       "配置。关闭即停看门狗并收口侧车"), page);
    m_gahKeepAliveSwitch = new ToggleSwitch(gahKeepCard);
    m_gahKeepAliveSwitch->setChecked(Settings::instance().gahKeepAlive());
    connect(m_gahKeepAliveSwitch, &QAbstractButton::toggled, this, [this](bool on) {
        Settings::instance().setGahKeepAlive(on);
        if (m_services && m_services->gahSetKeepAlive)
            m_services->gahSetKeepAlive(on);
    });
    gahKeepCard->setTrailingWidget(m_gahKeepAliveSwitch);
    gahGroup->addCard(gahKeepCard);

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
    gahGroup->addCard(gahStatusCard);

    // 对话入口（M2 三视图已开放）：默认浏览器打开带 token 的本机页面
    auto *gahEntryCard = new SettingCard(
        QStringLiteral("对话入口"),
        QStringLiteral("打开 GAH 管家三视图（对话 / 动态 / 任务）——默认浏览器"
                       "打开带令牌的本机页面；侧车不在则自动拉起"), page);
    auto *gahOpenBtn = new QPushButton(QStringLiteral("打开"), gahEntryCard);
    connect(gahOpenBtn, &QPushButton::clicked, this, [this] {
        if (m_services && m_services->gahOpenChat)
            m_services->gahOpenChat();
    });
    gahEntryCard->setTrailingWidget(gahOpenBtn);
    gahGroup->addCard(gahEntryCard);

    // ---- 传统 DSH 管线（过渡期）：打开入口 + 自动化任务两开关，原样收纳 ----
    auto *openGroup = new SettingCardGroup(QStringLiteral("传统 DSH 管线（退役前过渡）"), page);
    lay->addWidget(openGroup);
    auto *openCard = new SettingCard(
        QStringLiteral("打开 DeepSeek Harness（网页版）"),
        QStringLiteral("呼出方式：Ctrl+G，或点右侧按钮——默认浏览器打开"
                       "带令牌的本机页面；模型与权限等在管家页面内配置"), page);
    auto *openBtn = new QPushButton(QStringLiteral("打开"), openCard);
    connect(openBtn, &QPushButton::clicked, this, [this] {
        if (m_services && m_services->dshOpenChat)
            m_services->dshOpenChat();
    });
    openCard->setTrailingWidget(openBtn);
    openGroup->addCard(openCard);

    // 待办自动管理（T-089）：自有持久化路径不经 commitSettings（与开机启动
    // 按钮同款）——切换即写 ini 并同步 dsh 托管 schedule（开=注入每小时任务、
    // 关=移除；桌面端在跑时推迟下次启动）
    auto *todoCard = new SettingCard(
        QStringLiteral("待办自动管理"),
        QStringLiteral("AI 每小时从活动与记录中推断待办线索，自动增删改查桌面日历代办"
                       "（关闭即移除管家里的对应定时任务；代办颜色：白=等待、"
                       "绿=完成、红=超时）"), page);
    m_dshTodoSwitch = new ToggleSwitch(todoCard);
    m_dshTodoSwitch->setChecked(Settings::instance().dshTodoAutoManage());
    connect(m_dshTodoSwitch, &QAbstractButton::toggled, this, [this](bool on) {
        Settings::instance().setDshTodoAutoManage(on);
        if (m_services && m_services->dshSyncTodoAutoManage)
            m_services->dshSyncTodoAutoManage();
    });
    todoCard->setTrailingWidget(m_dshTodoSwitch);
    openGroup->addCard(todoCard);

    // DSH 保活（T-089 批注，用户拍板"随启动拉起+看门狗"；T-104 宿主换网页版）：
    // 三条托管定时任务的执行宿主是 DSH 进程——保活是它们的可靠性前提。
    // 同样自有持久化路径
    auto *keepCard = new SettingCard(
        QStringLiteral("DSH 随 GoodyBox 常驻"),
        QStringLiteral("GoodyBox 启动时后台拉起 DeepSeek Harness 网页版"
                       "（本机 sidecar），之后每分钟检查一次、不在就自动拉回——"
                       "记录归纳/月报探查/待办自动管理等定时任务只在 "
                       "DSH 运行时执行，关闭本开关后需要手动唤起"), page);
    m_dshKeepAliveSwitch = new ToggleSwitch(keepCard);
    m_dshKeepAliveSwitch->setChecked(Settings::instance().dshDesktopKeepAlive());
    connect(m_dshKeepAliveSwitch, &QAbstractButton::toggled, this, [this](bool on) {
        Settings::instance().setDshDesktopKeepAlive(on);
        if (m_services && m_services->dshSetDesktopKeepAlive)
            m_services->dshSetDesktopKeepAlive(on);
    });
    keepCard->setTrailingWidget(m_dshKeepAliveSwitch);
    openGroup->addCard(keepCard);

    lay->addWidget(makeHint(QStringLiteral(
        "GAH 管家与 DSH 并存运行、互不触碰（独立家目录）；关闭管家窗口只是"
        "回到托盘，定时任务与在途回答不会中断。DSH 传统管线随 GAH 验收"
        "（A1~A6）后退役。")));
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
    auto *appearanceGroup = new SettingCardGroup(QStringLiteral("外观"), page);
    lay->addWidget(appearanceGroup);

    auto *themeCard = new SettingCard(QStringLiteral("配色方案"),
                                      QStringLiteral("日历底色与文字配色，即时生效"), page);
    m_calThemeCombo = new QComboBox(themeCard);
    for (const QString &id : calendarThemeIds()) {
        // 色卡小图标：取各主题底板色，下拉里一眼分辨
        const CalendarThemeTokens tk = calendarThemeTokens(id);
        QPixmap swatch(28, 28);
        swatch.fill(tk.panelSolid);
        QPainter swatchPainter(&swatch);
        swatchPainter.setPen(QPen(QColor(255, 255, 255, 70), 2));
        swatchPainter.drawRect(1, 1, 25, 25);
        swatchPainter.end();
        m_calThemeCombo->addItem(QIcon(swatch), calendarThemeTitle(id), id);
    }
    const qsizetype themeIdx = calendarThemeIds().indexOf(cal.appearanceTheme);
    m_calThemeCombo->setCurrentIndex(themeIdx < 0 ? 0 : int(themeIdx));
    m_calThemeCombo->setMinimumWidth(150);
    themeCard->setTrailingWidget(m_calThemeCombo);
    appearanceGroup->addCard(themeCard);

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
    const FluentTokens t = fluentTheme(systemSchemeDark());
    // 多参 .arg 单趟替换（10 占位符，variadic arg 单趟多数字匹配）
    setStyleSheet(QStringLiteral(
                      "#settingsDialog { background: %1; }"
                      "#settingsNav { background: %1; border-right: 1px solid %2; }"
                      "#navTitle { color: %3; font-size: 20px; font-weight: 600;"
                      "  padding: 6px 8px 8px 8px; }"
                      "QListWidget#settingsNavList { background: transparent; border: none;"
                      "  outline: 0; font-size: 14px; }"
                      // Win11 NavigationView 语义：选中项左侧 3px accent 指示条；
                      // 全部 item 常挂透明 3px 左边框，选中切换无文本位移
                      "QListWidget#settingsNavList::item { color: %3;"
                      "  padding: 9px 14px 9px 11px; border-left: 3px solid transparent;"
                      "  border-radius: 4px; margin: 1px 6px; }"
                      "QListWidget#settingsNavList::item:hover { background: %4; }"
                      "QListWidget#settingsNavList::item:selected { background: %5;"
                      "  border-left-color: %10; color: %3; font-weight: 600; }"
                      "QStackedWidget#settingsPages { background: %1; }"
                      "QScrollArea#settingsPageScroll { background: %1; border: none; }"
                      "QWidget#settingsPage { background: %1; }"
                      "#settingsPageTitle { color: %3; font-size: 24px; font-weight: 600; }"
                      "#settingGroupTitle { color: %3; font-size: 14px; font-weight: 600;"
                      "  padding-left: 2px; }"
                      "QFrame#settingCardGroup { background: %6; border: 1px solid %7;"
                      "  border-radius: 8px; }"
                      "QWidget#settingCard { background: transparent; }"
                      "QWidget#settingCard:hover { background: %8; }"
                      "#settingCardTitle { color: %3; font-size: 14px; font-weight: 600;"
                      "  background: transparent; }"
                      "#settingCardDesc { color: %9; font-size: 12px;"
                      "  background: transparent; }")
                      .arg(t.bgBase, t.divider, t.textPrimary, t.bgSubtle, t.accentSoft,
                           t.bgCard, t.cardStroke, t.bgCardHover, t.textSecondary,
                           t.accent) +
                  QStringLiteral("QWidget#settingCardSeparator { background: %1; }"
                                 "#settingsHint { color: %2; font-size: 12px; }"
                                 "QToolButton { background: %3; border: 1px solid %4;"
                                 "  border-radius: 4px; padding: 4px 10px; color: %5; }"
                                 "QToolButton:hover { background: %6; }")
                      .arg(t.divider, t.textTertiary, t.ctrlBg, t.ctrlBorder,
                           t.textPrimary, t.ctrlHover) +
                  fluentInputQss(t) + fluentButtonQss(t) + fluentScrollBarQss(t));
    applyFluentWindowChrome(this, t.dark);
}

} // namespace goodybox
