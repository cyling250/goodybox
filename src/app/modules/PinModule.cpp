#include "PinModule.h"

#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QGuiApplication>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QScreen>
#include <QTimer>
#include <algorithm>

#include "../AppServices.h"
#include "core/monitor/OwnWriteGuard.h" // T-047-CLIP
#include "core/ocr/RapidOcrService.h"
#include "core/settings/Settings.h"
#include "core/translation/Translator.h"
#include "ui/pin/PinWindow.h"

namespace goodybox {

// 仅作 QObject 接线中枢；无常驻运行期对象（贴图窗口按次建、随关随销）
PinModule::PinModule(QObject *parent)
    : QObject(parent)
{
}

void PinModule::init(AppServices &services)
{
    m_services = &services;

    // 贴图 OCR/翻译的专属翻译服务（单服务单消费者；设置直读，与划词卡片实例互不影响）
    m_translator = new Translator(this);
    connect(m_translator, &Translator::translateFinished, this,
            &PinModule::onTranslateFinished);

    // 贴剪贴板最新图片（默认 F3，T-097 起设置页可配 hotkey/pinVk|pinMod）。
    // 热键在原生事件过滤器中触发：UI 操作（窗口创建/激活）延迟到事件循环，
    // 避免时序问题。
    services.registerHotKey(Settings::instance().pinHotKeyVk(),
                            Settings::instance().pinHotKeyModifiers(), [this] {
        QTimer::singleShot(0, QCoreApplication::instance(),
                           [this] { pinFromClipboard(); });
    }, QStringLiteral("pin"));
}

void PinModule::pinFromClipboard()
{
    // 截图模式：先复制当前截图（含标注）并关闭截图模式（作为"剪贴板最新内容"），
    // 同时取本次选区位置作为张贴位置
    QRect captureSel;
    if (m_services->captureIntercept)
        captureSel = m_services->captureIntercept();

    // 从剪贴板取最新图片张贴；剪贴板为文字时 pixmap 为空 → 无响应
    const QPixmap img = QGuiApplication::clipboard()->pixmap();
    if (img.isNull())
        return;

    // 张贴位置：本次截图位置 > 最近一次确认截图位置 > 鼠标当前位置（作为左上角点）
    QPoint pos;
    if (!captureSel.isEmpty())
        pos = captureSel.topLeft();
    else if (!m_services->lastCaptureRect.isEmpty())
        pos = m_services->lastCaptureRect.topLeft();
    else
        pos = QCursor::pos();

    // 跨屏混合 DPI（R3 #2）：仅当本次 F3 拦截了进行中的截图时，剪贴板内容
    // 才可确定来自该选区所在屏——以选区左上角所在屏 dpr 作为内容源屏 dpr 传入；
    // 其余来源（纯剪贴板图）源屏未知，传 0 维持旧行为（PinWindow 按张贴屏反推）
    qreal sourceDpr = 0.0;
    if (!captureSel.isEmpty())
    {
        if (const QScreen *scr = QGuiApplication::screenAt(captureSel.topLeft()))
            sourceDpr = scr->devicePixelRatio();
    }

    // 多张贴图并存：每次 F3 创建新实例，互不影响；关闭时（WA_DeleteOnClose）自动销毁
    auto *pin = new PinWindow();
    // 右键「识别文字 / 翻译 / 交给管家」：context = pin，窗口销毁自动断连
    connect(pin, &PinWindow::ocrRequested, this, &PinModule::onPinOcrRequested);
    connect(pin, &PinWindow::translateRequested, this, &PinModule::onPinTranslateRequested);
    connect(pin, &PinWindow::butlerRequested, this, &PinModule::onPinButlerRequested);
    pin->pin(img, pos, sourceDpr);
}

// ---- 贴图 OCR / 翻译（结果走托盘气泡 + 剪贴板，不弹交互窗） ----

// 贴图右键「识别文字」入口：纯 OCR
void PinModule::onPinOcrRequested(const QPixmap &img)
{
    m_ocrAction = OcrAction::CopyOnly;
    startPinOcr(img);
}

// 「翻译」入口：OCR 后按记忆目标语言续翻
void PinModule::onPinTranslateRequested(const QPixmap &img)
{
    m_ocrAction = OcrAction::Translate;
    startPinOcr(img);
}

// 「交给管家」入口：离线 OCR 抽字后直投 GAH（识别时间自动建待办，或归档为笔记进 00_Inbox）
void PinModule::onPinButlerRequested(const QPixmap &img)
{
    m_ocrAction = OcrAction::SendToButler;
    startPinOcr(img);
}

void PinModule::startPinOcr(const QPixmap &img)
{
    RapidOcrService *ocr = m_services->ocr;
    if (!ocr || !ocr->available()) {
        if (m_services->notify)
            m_services->notify(QStringLiteral("贴图 OCR"), QStringLiteral("OCR 引擎不可用"));
        return;
    }
    if (ocr->busy()) {
        if (m_services->notify)
            m_services->notify(QStringLiteral("贴图 OCR"),
                               QStringLiteral("OCR 正在识别截图，请稍后再试"));
        return;
    }
    // 单次请求连接（SingleShotConnection：回包后自动断开，不与截图模块的常驻
    // 连接互相干扰；结果归属防护另见 OcrController::onBoxes 的 m_ocrPending）
    connect(ocr, &RapidOcrService::ocrBoxesFinished, this, &PinModule::onPinOcrFinished,
            Qt::SingleShotConnection);
    ocr->recognizeBoxes(img.toImage());
    if (m_services->notify)
        m_services->notify(QStringLiteral("贴图 OCR"), QStringLiteral("正在识别…"));
}

void PinModule::onPinOcrFinished(bool ok, const QVector<OcrBox> &boxes, const QString &error)
{
    if (!ok) {
        if (m_services->notify)
            m_services->notify(QStringLiteral("贴图 OCR"),
                               error.isEmpty() ? QStringLiteral("未识别到文字") : error);
        return;
    }
    // 行序重排（阅读顺序：先上后下、同行先左后右）后拼接，与截图翻译
    // 共用一实现（T-062 去重），见 joinOcrBoxesText
    const QString text = joinOcrBoxesText(boxes);
    if (text.isEmpty()) {
        if (m_services->notify)
            m_services->notify(QStringLiteral("贴图 OCR"), QStringLiteral("未识别到文字"));
        return;
    }

    // 仅识别：文本进剪贴板；交给管家：直投 GAH 建待办/存笔记；翻译：续翻进剪贴板
    if (m_ocrAction == OcrAction::CopyOnly) {
        QGuiApplication::clipboard()->setText(text);
        OwnWriteGuard::noteSelfWrite(); // T-047-CLIP：自写排除
        if (m_services->notify)
            m_services->notify(QStringLiteral("贴图 OCR"), QStringLiteral("文字已复制到剪贴板"));
        return;
    }
    if (m_ocrAction == OcrAction::SendToButler) {
        if (m_services && m_services->submitAgentEvent) {
            const QString prompt =
                QStringLiteral("我刚截了一张图，离线 OCR 提取的文字如下：\n\n```\n%1\n```\n\n"
                               "请帮我智能处理：\n"
                               "1. 如果内容包含会议、日程、截止时间或待办事项，直接用 goodybox-cli todo_add 帮我写入桌面日历待办（标题≤10字，细节写进 desc）；\n"
                               "2. 同时把这段截图文字整理成清晰笔记存进 workspace/00_Inbox/ 方便日后全盘搜索；\n"
                               "3. 用 2~3 句话把处理结果写入 outbox/ 弹窗告诉我。")
                    .arg(text.left(4000));
            m_services->submitAgentEvent(QStringLiteral("manual"), prompt);
            if (m_services->notify)
                m_services->notify(QStringLiteral("已交给 GAH 管家"),
                                   QStringLiteral("已识别 %1 字，正在后台建待办并归档笔记…").arg(text.size()));
        } else if (m_services && m_services->notify) {
            m_services->notify(QStringLiteral("交给管家失败"), QStringLiteral("GAH 管家未就绪"));
        }
        return;
    }
    // Translator 单请求在途（busy 即早退、无回包）：忙时直接发起会被静默丢弃，
    // 托盘气泡告知（通道与文案风格沿 startPinOcr 的 busy 先例）
    if (m_translator->busy()) {
        if (m_services->notify)
            m_services->notify(QStringLiteral("贴图翻译"),
                               QStringLiteral("上一次翻译仍在进行中，请稍后再试"));
        return;
    }
    m_translator->translate(text, QStringLiteral("auto"),
                            Settings::instance().translateTargetLang(), false);
}

void PinModule::onTranslateFinished(bool ok, const QString &result, const QString &error)
{
    if (ok) {
        QGuiApplication::clipboard()->setText(result);
        OwnWriteGuard::noteSelfWrite(); // T-047-CLIP：自写排除
        if (m_services->notify)
            m_services->notify(QStringLiteral("贴图翻译"), QStringLiteral("译文已复制到剪贴板"));
    } else {
        if (m_services->notify)
            m_services->notify(QStringLiteral("贴图翻译"),
                               QStringLiteral("翻译失败：%1").arg(error));
    }
}

} // namespace goodybox
