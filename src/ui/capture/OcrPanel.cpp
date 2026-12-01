#include "OcrPanel.h"

#include "core/monitor/OwnWriteGuard.h" // T-047-CLIP
#include "core/settings/Settings.h"
#include "core/translation/Languages.h"
#include "ui/ThemeColors.h" // systemSchemeDark
#include "ui/theming/FluentTheme.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QTextEdit>
#include <QComboBox>
#include <QPushButton>
#include <QProgressBar>
#include <QGraphicsOpacityEffect>
#include <QVariantAnimation>
#include <QFrame>
#include <QGuiApplication>
#include <QStyleHints>
#include <QPalette>
#include <QLineEdit>
#include <QClipboard>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h> // SPI_GETCLIENTAREAANIMATION（系统"关闭动画效果"检查）
#endif

namespace goodybox {

namespace {

// 文本区内联样式模板（QTextEdit 颜色不走父级样式表，见 applyTheme 内说明）。
// 参数化文字色：忙态占位需以 textTertiary 重生成同款样式（TranslateCard 已有
// 同构先例；本批不加跨文件共享组件，本函数仅文件局部）。颜色一律从 fluentTheme() 取
QString editSheet(const QString &textColor, const QString &bg, const QString &border,
                  const QString &focusBorder)
{
    return QStringLiteral(
        "QTextEdit { color: %1; background: %2; border: 1px solid %3;"
        "  border-radius: 4px; padding: 4px; font-size: 13px; }"
        "QTextEdit:focus { border-color: %4; }").arg(textColor, bg, border, focusBorder);
}

#ifdef Q_OS_WIN
// 系统"关闭动画效果"（辅助功能：在窗口内显示动画元素）关闭时跳过入场淡入；
// 查询失败按开启处理——宁可照常淡入，不因误判把面板卡在半透明
bool clientAreaAnimationEnabled()
{
    BOOL enabled = TRUE;
    if (!SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0))
        return true;
    return enabled != FALSE;
}
#endif

} // namespace

OcrPanel::OcrPanel(QWidget *parent)
    : QWidget(parent)
{
    // 面板自身使用箭头光标
    setCursor(Qt::ArrowCursor);

    // 跟随系统明暗主题（本类在 goodybox 命名空间，样式表类型选择器
    // "OcrPanel {...}" 匹配不到，须用 objectName ID 选择器）。
    // applyTheme() 在构造末尾调用——内含对子控件的调色板设置
    setObjectName("ocrPanel");
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
            this, &OcrPanel::applyTheme);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);

    // 标题行：OCR 标签 + 关闭按钮
    auto *headerRow = new QHBoxLayout;
    auto *titleLabel = new QLabel(QStringLiteral("OCR 识别"), this);
    headerRow->addWidget(titleLabel);
    headerRow->addStretch(1);
    m_closeBtn = new QPushButton(QStringLiteral("✕"), this);
    m_closeBtn->setObjectName("ocrCloseBtn");
    m_closeBtn->setFixedSize(20, 20);
    m_closeBtn->setToolTip(QStringLiteral("关闭面板"));
    headerRow->addWidget(m_closeBtn);
    layout->addLayout(headerRow);

    // 上半部分：OCR 识别到的文字（只读，多行）
    // 不设占位提示文字：本应用没有用户输入场景，灰色提示字与约定不符
    m_ocrEdit = new QTextEdit(this);
    m_ocrEdit->setReadOnly(true);
    m_ocrEdit->setMinimumHeight(90);
    layout->addWidget(m_ocrEdit, 1);

    // 区段分隔线
    auto *sectionSep = new QFrame(this);
    sectionSep->setFrameShape(QFrame::HLine);
    layout->addWidget(sectionSep);

    // 中间：翻译选项（从 A 到 B）+ 翻译按钮
    auto *toolRow = new QHBoxLayout;
    toolRow->setSpacing(4);
    m_fromCombo = new QComboBox(this);
    m_fromCombo->addItems(languageDisplays());
    toolRow->addWidget(m_fromCombo);
    auto *arrow = new QLabel(QStringLiteral("→"), this);
    toolRow->addWidget(arrow);
    m_toCombo = new QComboBox(this);
    // 不可编辑（与划词卡片一致）：可编辑下拉的手输文本会经 currentTextChanged
    // 直写 Settings 持久化，产生垃圾目标语言值
    m_toCombo->setEditable(false);
    m_toCombo->addItems(languageDisplays().mid(1));
    // 恢复记忆的目标语言（用户上次切换的语言，划词卡片与文字栏共用）
    m_toCombo->setCurrentText(langCodeToDisplay(Settings::instance().translateTargetLang()));
    // 用户切换目标语言 → 立即记忆
    connect(m_toCombo, &QComboBox::currentTextChanged, this, [](const QString &display) {
        Settings::instance().setTranslateTargetLang(displayToLangCode(display));
    });
    toolRow->addWidget(m_toCombo, 1);
    m_translateBtn = new QPushButton(QStringLiteral("翻译"), this);
    m_translateBtn->setToolTip(QStringLiteral("将识别文字翻译为目标语言（需手动点击）"));
    toolRow->addWidget(m_translateBtn);
    layout->addLayout(toolRow);

    // 区段分隔线
    auto *sectionSep2 = new QFrame(this);
    sectionSep2->setFrameShape(QFrame::HLine);
    layout->addWidget(sectionSep2);

    // 下半部分：翻译结果（只读）
    m_translateEdit = new QTextEdit(this);
    m_translateEdit->setReadOnly(true);
    m_translateEdit->setMinimumHeight(60);
    layout->addWidget(m_translateEdit, 1);

    // 翻译结果下方：一键复制 + 等待占位条
    auto *copyRow = new QHBoxLayout;
    // 盲等待占位：不定进度条（setRange(0,0) 即 indeterminate），busy 期显示在
    // 结果区底部，回包即撤（见 setBusy——所有忙态出口都经 setBusy(false)）。
    // 样式在 applyTheme 的 QProgressBar 规则
    m_busyBar = new QProgressBar(this);
    m_busyBar->setRange(0, 0);
    m_busyBar->setTextVisible(false);
    m_busyBar->setFixedHeight(4);
    m_busyBar->setVisible(false);
    copyRow->addWidget(m_busyBar, 1);
    copyRow->addStretch(0); // 拉伸 0：占位条可见时独占余宽成"一条"；隐藏时 Expanding 策略仍把按钮推到右侧
    m_copyBtn = new QPushButton(QStringLiteral("复制译文"), this);
    m_copyBtn->setToolTip(QStringLiteral("复制翻译结果到剪贴板"));
    m_copyBtn->setEnabled(false);
    copyRow->addWidget(m_copyBtn);
    layout->addLayout(copyRow);

    // 翻译按钮：手动触发
    connect(m_translateBtn, &QPushButton::clicked, this, [this] {
        const QString text = m_ocrText.trimmed();
        if (!text.isEmpty())
            emit translateRequested(text, sourceLang(), targetLang());
    });

    // 复制按钮：把翻译结果写入剪贴板并短暂反馈
    connect(m_copyBtn, &QPushButton::clicked, this, [this] {
        const QString text = m_translateEdit->toPlainText();
        if (text.isEmpty())
            return;
        QGuiApplication::clipboard()->setText(text);
        OwnWriteGuard::noteSelfWrite(); // T-047-CLIP：自写排除
        m_copyBtn->setText(QStringLiteral("已复制"));
        QTimer::singleShot(1200, this, [this] {
            m_copyBtn->setText(QStringLiteral("复制译文"));
        });
    });

    // 关闭按钮：隐藏面板 + 清除内容（无外部清理动作——原 closed() 信号零接收者，
    // T-062 已删除）
    connect(m_closeBtn, &QPushButton::clicked, this, [this] {
        m_ocrText.clear();
        m_ocrEdit->clear();
        m_translateEdit->clear();
        // 翻译等待期点 ✕ 的撤占兜底（与 setBusy(false) 同口径）：迟到回包前
        // 重开面板不留 busyBar 与置灰忙态样式
        m_busyBar->setVisible(false);
        m_translateEdit->setStyleSheet(m_editSheet);
        m_copyBtn->setEnabled(false);
        hide();
    });

    // 全部子控件就绪后应用主题（内含对编辑框/下拉的调色板设置）
    applyTheme();
}

void OcrPanel::applyTheme()
{
    // 2026-11-19 改版 M3：ThemeColors → Fluent token（值替换，双通道纪律不变）
    const FluentTokens t = fluentTheme(systemSchemeDark());
    // 文本框颜色直接写在控件自身：父级样式表的 QTextEdit color 在部分
    // Win10 渲染路径下不生效（见 TranslateCard 同款处理）。模板参数化为文件
    // 局部函数（见文件头注释），存 m_editSheet 供 setBusy(false) 恢复正常色
    const QString sheet = editSheet(t.textPrimary, t.ctrlBg, t.cardStroke, t.accent);
    m_ocrEdit->setStyleSheet(sheet);
    m_translateEdit->setStyleSheet(sheet);
    m_editSheet = sheet;
    // 等待占位跟随主题：busy 期间把结果区钉回置灰占位样式，避免主题切换后
    // 占位文案落回主文字色（明暗两套 token 各自成立）
    if (m_busyBar && m_busyBar->isVisible())
        m_translateEdit->setStyleSheet(editSheet(t.textTertiary, t.ctrlBg, t.cardStroke, t.accent));

    setStyleSheet(QString(
        "#ocrPanel { background: %1; border: 1px solid %2; border-radius: 8px; }"
        "QComboBox { background: %3; border: 1px solid %4; border-radius: 4px;"
        "  color: %5; padding: 2px 4px; }"
        "QComboBox:focus { border-color: %6; }"
        "QComboBox QAbstractItemView { background: %3; color: %5; }"
        "QPushButton { background: %3; border: 1px solid %4; border-radius: 4px;"
        "  color: %5; padding: 2px 10px; font-size: 12px; }"
        "QPushButton:hover { background: %7; border-color: %6; color: %6; }"
        "QPushButton:disabled { color: %8; border-color: %4; background: %7; }"
        "QLabel { color: %5; font-size: 12px; }"
        "QFrame { color: %9; }"
        "QPushButton#ocrCloseBtn { background: transparent; border: none;"
        "  color: %10; font-size: 14px; }"
        "QPushButton#ocrCloseBtn:hover { color: %5; }"
        "QProgressBar { background: %3; border: none; border-radius: 2px; }"
        "QProgressBar::chunk { background: %6; border-radius: 2px; }")
        .arg(t.bgCard, t.cardStroke, t.ctrlBg, t.cardStroke, t.textPrimary,
             t.accent, t.ctrlHover, t.textDisabled, t.divider, t.textTertiary));

    // 与 TranslateCard 同理：把 Text 角色三个组都钉到主题文字色，
    // 内部背景钉 Base/Window，避免任何系统样式路径下 QSS 不生效
    const QBrush textBrush{QColor(t.textPrimary)};
    const QBrush editBgBrush{QColor(t.ctrlBg)};
    for (QTextEdit *edit : {m_ocrEdit, m_translateEdit}) {
        QPalette pal = edit->palette();
        for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive,
                                                 QPalette::Disabled}) {
            pal.setBrush(group, QPalette::Text, textBrush);
            pal.setBrush(group, QPalette::HighlightedText, textBrush);
            pal.setBrush(group, QPalette::Base, editBgBrush);
            pal.setBrush(group, QPalette::Window, editBgBrush);
        }
        edit->setPalette(pal);
        edit->setAutoFillBackground(true);
    }
    for (QComboBox *combo : {m_fromCombo, m_toCombo}) {
        QPalette pal = combo->palette();
        for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive,
                                                 QPalette::Disabled}) {
            pal.setBrush(group, QPalette::Text, textBrush);
            pal.setBrush(group, QPalette::ButtonText, textBrush);
            pal.setBrush(group, QPalette::Base, editBgBrush);
        }
        combo->setPalette(pal);
        if (QLineEdit *line = combo->lineEdit()) // 可编辑下拉的内嵌输入框
            line->setPalette(pal);
    }
}

void OcrPanel::setOcrText(const QString &text)
{
    m_ocrText = text;
    m_ocrEdit->setPlainText(text);
}

void OcrPanel::setTranslateText(const QString &text)
{
    m_translateEdit->setPlainText(text);
    m_copyBtn->setEnabled(!text.isEmpty());
}

QString OcrPanel::sourceLang() const
{
    return displayToLangCode(m_fromCombo->currentText());
}

QString OcrPanel::targetLang() const
{
    return displayToLangCode(m_toCombo->currentText());
}

void OcrPanel::setBusy(bool busy)
{
    m_translateBtn->setDisabled(busy);
    m_translateBtn->setText(busy ? QStringLiteral("翻译中…") : QStringLiteral("翻译"));
    // 翻译进行中不允许复制（避免复制到"翻译中…"占位文本）
    m_copyBtn->setEnabled(!busy && !m_translateEdit->toPlainText().isEmpty());
    // 盲等待占位（同 TranslateCard）：置灰"正在翻译…"（textTertiary）+ 底部不定
    // 进度条。busy=false 即撤——回包成败（CaptureWindow 的 translateFinished
    // 处理器）、会话复位、OCR 失败收口（OcrController）全部经 setBusy(false)。
    // 【译】路径先经 setTranslateText("翻译中…") 再进本函数，此处统一覆盖
    if (busy) {
        const FluentTokens t = fluentTheme(systemSchemeDark());
        m_translateEdit->setStyleSheet(editSheet(t.textTertiary, t.ctrlBg, t.cardStroke, t.accent));
        m_translateEdit->setPlainText(QStringLiteral("正在翻译…"));
        m_busyBar->setVisible(true);
    } else {
        m_busyBar->setVisible(false);
        m_translateEdit->setStyleSheet(m_editSheet); // 恢复主题正常色，承接结果文案
    }
}

// 入场淡入：本面板是 CaptureWindow 的子控件，QGraphicsOpacityEffect 对子控件
// 渲染正常（QTBUG-17339 只影响顶层窗口）；动画结束移除 effect，避免常驻离屏
// 渲染开销。只动 opacity，不阻塞交互；系统"关闭动画效果"时整体跳过
void OcrPanel::startFadeIn()
{
#ifdef Q_OS_WIN
    if (!clientAreaAnimationEnabled())
        return;
#endif
    if (m_fadeAnim) {
        // 快速重复打开时掐掉上一轮：运行中 stop() 同步触发 finished 槽
        //（撤 effect + deleteLater + 指针清空），已停止则手动补清理
        m_fadeAnim->stop();
        if (m_fadeAnim)
            m_fadeAnim->deleteLater();
        m_fadeAnim = nullptr;
    }
    if (m_fadeEffect) {
        setGraphicsEffect(nullptr); // 同步 delete 旧 effect（finished 槽已撤则跳过）
        m_fadeEffect = nullptr;
    }
    auto *effect = new QGraphicsOpacityEffect(this);
    effect->setOpacity(0.0);
    setGraphicsEffect(effect);
    m_fadeEffect = effect;
    auto *anim = new QVariantAnimation(this);
    anim->setDuration(150);
    anim->setStartValue(0.0);
    anim->setEndValue(1.0);
    connect(anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        if (m_fadeEffect)
            m_fadeEffect->setOpacity(value.toDouble());
    });
    connect(anim, &QVariantAnimation::finished, this, [this, anim] {
        anim->deleteLater(); // 不在 finished 槽内同步析构发送者
        m_fadeAnim = nullptr;
        // 动画结束移除 effect（setGraphicsEffect(nullptr) 同步 delete），
        // 避免常驻离屏渲染开销（工单要求）
        setGraphicsEffect(nullptr);
        m_fadeEffect = nullptr;
    });
    m_fadeAnim = anim;
    anim->start();
}

// 面板每次显示（新截图翻译任务）源语言回到"自动检测"：只有目标语言做记忆，
// 源语言交给模型自动识别（面板打开期间用户仍可手动指定）
void OcrPanel::showEvent(QShowEvent *event)
{
    startFadeIn(); // 入场淡入（系统"关闭动画效果"时内部自动跳过）
    m_fromCombo->setCurrentIndex(0);
    // R6-B4: 目标语言双入口失步同步（划词卡片与本面板共用
    // translateTargetLang 设置，但显示侧此前只在构造时读一次）——按设置
    // 重读对齐 combo 当前项；同步期 blockSignals 防止 currentTextChanged
    // 回写设置形成环路。翻译行为本身所见即所得，此处只对齐显示值
    const QSignalBlocker block(m_toCombo);
    m_toCombo->setCurrentText(langCodeToDisplay(Settings::instance().translateTargetLang()));
    QWidget::showEvent(event);
}

} // namespace goodybox