#include "CaptureHistoryJob.h"

#include "core/ocr/RapidOcrService.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QJsonDocument>
#include <QPointer>
#include <QThreadPool>
#include <QTimer>

namespace poptools {

namespace {
constexpr int kOcrTimeoutMs = 120000;  // 单张 OCR 看门狗（引擎冷启动余量）
} // namespace

CaptureHistoryJob::CaptureHistoryJob(const QString &dataRoot, RapidOcrService *ocr,
                                     QObject *parent)
    : QObject(parent)
    , m_dataRoot(dataRoot)
    , m_ocr(ocr)
{
    m_timer.setInterval(15 * 60 * 1000); // 15min 一轮
    connect(&m_timer, &QTimer::timeout, this, &CaptureHistoryJob::tick);
    QTimer::singleShot(2 * 60 * 1000, this, &CaptureHistoryJob::tick); // 启动 2min 首扫
    m_timer.start();

    // OCR 看门狗（现值沿用 120s）：RapidOcrService 自带 20s 请求看门狗且失败路径
    // 必发 ocrBoxesFinished，服务存活时本看门狗不可达；仅共享服务忙时静默丢请求
    //（recognizeBoxes 忙即早退、无回包，读服务源码确认）等场景兜底，状态机不永久挂起
    m_ocrWatchdog.setSingleShot(true);
    m_ocrWatchdog.setInterval(kOcrTimeoutMs);
    connect(&m_ocrWatchdog, &QTimer::timeout, this, &CaptureHistoryJob::onOcrWatchdog);

    // 共享 OCR 服务回包（红线 3）：本对象与截图翻译/贴图 OCR 共用一个引擎，
    // 回包处理前经 m_busy 归属校验（仿 OcrController::m_ocrPending 先例）——
    // 非本对象在途时整包忽略；连接随本对象析构自动断连（共享服务寿命长于本对象）
    if (m_ocr)
        connect(m_ocr, &RapidOcrService::ocrBoxesFinished, this,
                &CaptureHistoryJob::onOcrFinished);
}

void CaptureHistoryJob::tick()
{
    // 清理每日一轮（启动首轮即触发当日标记）
    const int today = QDate::currentDate().dayOfYear();
    const bool doPrune = (m_lastPruneDay != today);

    // 任务不堆叠：上一轮 worker（清理/扫描）或 OCR 回包未完，本轮跳过。
    // 清理旗标不在早退路径消费——当日首轮落在在途期间时旗标保留，由下轮 tick 补跑，
    // 防止"标记完成却未执行"（基线语义：清理不受 busy 影响，此处只延后不丢失）
    if (m_scanBusy || m_busy)
        return;

    // 引擎缺失/不可用：只清理不标注（可用性检查先于扫描/解码，与原实现一致）
    const bool labeling = m_ocr && m_ocr->available();
    if (!doPrune && !labeling)
        return;

    // 主线程只投递（红线 1）：目录树清理 + 未标注扫描 + 大图解码全在 worker 执行。
    // worker 只捕值副本（dataRoot 与旗标），不碰本对象成员；交付走 QPointer 守卫 +
    // invokeMethod（IconService/RapidOcrService 先例）——对象销毁后整包丢弃，应用
    // 退出后无处投递即弃。
    // 清理旗标在投递成功路径上才消费（真正会执行清理时才置当日标记）
    if (doPrune)
        m_lastPruneDay = today;
    m_scanBusy = true;
    const QString dataRoot = m_dataRoot;
    QCoreApplication *app = QCoreApplication::instance();
    QPointer<CaptureHistoryJob> self(this);
    QThreadPool::globalInstance()->start([self, dataRoot, doPrune, labeling, app] {
        if (doPrune)
            pruneExpiredCaptures(dataRoot, QDateTime::currentDateTime());
        ScanResult result;
        if (labeling) {
            result.png = nextUnlabeledPng(dataRoot);
            if (!result.png.isEmpty()) {
                result.image = QImage(result.png);
                if (result.image.isNull()) {
                    QFile::remove(result.png); // 死图（半截/被删一半）：清掉防反复扫
                    result.png.clear();        // 本轮即收尾（与原主线程行为一致）
                }
            }
        }
        if (!app)
            return; // 应用已退出，无处投递
        if (!self)
            return; // 服务已亡：本轮结果作废
        QMetaObject::invokeMethod(self.data(), [self, result] {
            if (self)
                self->onScanDone(result);
        }, Qt::QueuedConnection);
    });
}

void CaptureHistoryJob::onScanDone(const ScanResult &result)
{
    m_scanBusy = false;
    if (result.png.isEmpty())
        return; // 无新图 / 死图已清：本轮收尾（下轮再扫）
    if (!m_ocr)
        return; // 防御：构造时非空才连接，正常不可达
    // 状态机进入 OCR 在途：归属标记 + 看门狗开表 + 发起识别（回包异步到达）
    m_busy = true;
    m_pendingPng = result.png;
    m_ocrWatchdog.start();
    m_ocr->recognizeBoxes(result.image);
    // 注：服务忙时 recognizeBoxes 静默丢弃（无回包）→ 看门狗按原超时语义收尾
}

void CaptureHistoryJob::onOcrFinished(bool ok, const QVector<OcrBox> &boxes, const QString &error)
{
    if (!m_busy)
        return; // 非本对象发起的回包（共享服务其他消费者）：忽略，防串
    m_busy = false;
    m_ocrWatchdog.stop();
    QString failure = error;
    if (!ok)
        failure = failure.isEmpty() ? QStringLiteral("OCR 失败") : failure;
    if (!failure.isEmpty())
        return; // 引擎类失败留待下轮重试（不给该图打永久"失败"标——侧车缺位即重试）
    const QString png = m_pendingPng;
    m_pendingPng.clear();
    finishLabeling(png, boxes);
}

void CaptureHistoryJob::onOcrWatchdog()
{
    if (!m_busy)
        return; // 回包已收：看门狗作废
    // 超时收尾：原实现嵌套 QEventLoop 等满 120s 退出时 boxes/failure 皆空、
    // 照常写空 OCR label——逐字保留该语义（硬约束：超时降级与现状一致）
    m_busy = false;
    const QString png = m_pendingPng;
    m_pendingPng.clear();
    finishLabeling(png, {});
}

void CaptureHistoryJob::finishLabeling(const QString &png, const QVector<OcrBox> &boxes)
{
    // 行序重排 + 逐框 text 直取拼接（与原实现逐字一致——服务侧已 trim 滤空，
    // 不过 joinOcrBoxesText 以保持 label.json 内容不变）
    QVector<OcrBox> sorted = boxes;
    sortOcrBoxesReadingOrder(sorted);
    QStringList lines;
    for (const auto &box : sorted)
        lines << box.text;
    const QJsonObject label =
        buildCaptureLabelObject(png, lines.join(QLatin1Char('\n')), QDateTime::currentDateTime());
    QFile f(captureLabelPathFor(png));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(QJsonDocument(label).toJson(QJsonDocument::Compact));
}

} // namespace poptools
