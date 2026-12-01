#pragma once

#include <QObject>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>

namespace goodybox {

class RapidOcrService;
struct OcrBox;

// 纯函数（pruneExpired 与单元测试共用）：截图文件是否已过保留期——修改时间
// 早于 now 往前推 retentionDays 天的截点即过期；恰等于截点不算过期（严格小于）
inline bool captureFileExpired(const QDateTime &lastModified, int retentionDays,
                               const QDateTime &now)
{
    return lastModified.toMSecsSinceEpoch()
           < now.addDays(-retentionDays).toMSecsSinceEpoch();
}

// ------------------------------------------------------------
// 以下纯函数族供 worker 线程（清理/扫描/组装）与单元测试共用——只依赖入参，
// 不触碰本对象成员（批 4 线程化：目录扫描/删文件/大图解码出主线程，红线 1）
// ------------------------------------------------------------

// 历史保留期（截图历史定时清理）
constexpr int kRetentionDays = 30;

// 侧车文件路径：PNG 路径直接加后缀
inline QString captureLabelPathFor(const QString &png)
{
    return png + QStringLiteral(".label.json");
}

// label.json 内容组装（字段逐项锁定：file / labeled_at(ISODate) / ocr，'\n' 分隔行）
inline QJsonObject buildCaptureLabelObject(const QString &png, const QString &ocrText,
                                           const QDateTime &labeledAt)
{
    return QJsonObject{{QStringLiteral("file"), png},
                       {QStringLiteral("labeled_at"), labeledAt.toString(Qt::ISODate)},
                       {QStringLiteral("ocr"), ocrText}};
}

// 过期清理：captures/年-月/*.png 过期即删（侧车随删），清空的月份目录回收。
// 只依赖 dataRoot 与 now，在 worker 线程执行
inline void pruneExpiredCaptures(const QString &dataRoot, const QDateTime &now)
{
    const QDir base(dataRoot + QStringLiteral("/captures"));
    if (!base.exists())
        return;
    for (const QFileInfo &month : base.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool monthEmpty = true;
        for (const QFileInfo &fi :
             QDir(month.absoluteFilePath()).entryInfoList({"*.png"}, QDir::Files)) {
            if (captureFileExpired(fi.lastModified(), kRetentionDays, now)) {
                QFile::remove(fi.absoluteFilePath());
                QFile::remove(captureLabelPathFor(fi.absoluteFilePath()));
            } else {
                monthEmpty = false;
            }
        }
        if (monthEmpty)
            base.rmdir(month.absoluteFilePath()); // 空月份目录回收
    }
}

// 最旧的未标注 PNG（绝对路径）；空 = 无。月份目录升序、月内文件名升序——
// 最旧优先（与清理衔接）
inline QString nextUnlabeledPng(const QString &dataRoot)
{
    const QDir base(dataRoot + QStringLiteral("/captures"));
    if (!base.exists())
        return QString();
    QStringList months;
    for (const QFileInfo &month : base.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        months << month.absoluteFilePath();
    months.sort(); // 月份升序：最旧的先标注（与清理衔接）
    for (const QString &month : months) {
        for (const QFileInfo &fi :
             QDir(month).entryInfoList({"*.png"}, QDir::Files, QDir::Name)) {
            if (!QFileInfo::exists(captureLabelPathFor(fi.absoluteFilePath())))
                return fi.absoluteFilePath();
        }
    }
    return QString();
}

// ============================================================
// CaptureHistoryJob：截图历史层后台服务（T-074，用户构想落地）。
//
// 职责：
//   * 标注：扫描 captures/年-月/*.png 中无侧车的图片 → RapidOCR 识别 →
//     写 <png>.label.json（OCR 文本 + 时间戳）——AI 截图管理的元数据层
//     （本地 OCR 零 token；深度解读由 dsh agent 按需经 MCP 工具做）；
//   * 清理：保留期 30 天，启动时 + 每日一轮（PNG 过期即删，侧车随删）。
//
// 节奏：启动 2min 首扫 + 15min 一轮（每轮标注 1 张，OCR 引擎懒启动、
// 逐张串行——与监控红线同口径：OCR 在服务子进程，主线程零重活）。
//
// 线程边界（批 4 收口，红线 1/3）：主线程 tick 只向线程池投递任务——目录树
// 清理、未标注扫描、大图解码全在 QThreadPool worker 执行，结果经 QPointer
// 守卫 + invokeMethod 回主线程；OCR 走共享服务异步回包（m_busy 归属校验，
// 仿 OcrController::m_ocrPending），看门狗超时兜底收尾，主线程零阻塞等待。
// ============================================================
class CaptureHistoryJob : public QObject
{
    Q_OBJECT
public:
    explicit CaptureHistoryJob(const QString &dataRoot, RapidOcrService *ocr,
                               QObject *parent = nullptr);

private slots:
    void tick(); // 主线程：一轮只投递 worker 任务（清理+扫描+解码），不做事

private:
    // worker 扫描交付：png 空 = 无可标注（目录缺失/全部已标注/死图已清）；
    // image 为挑中文件的解码结果（仅 png 非空时有意义）
    struct ScanResult
    {
        QString png;
        QImage image;
    };

    void onScanDone(const ScanResult &result); // worker 回包：挑中则发起 OCR
    void onOcrFinished(bool ok, const QVector<OcrBox> &boxes, const QString &error);
    void onOcrWatchdog(); // OCR 无回包看门狗：超时按原语义收尾
    void finishLabeling(const QString &png, const QVector<OcrBox> &boxes);

    QString m_dataRoot;
    RapidOcrService *m_ocr = nullptr;
    QTimer m_timer;
    QTimer m_ocrWatchdog;    // OCR 看门狗（原嵌套 QEventLoop 的 singleShot 语义）
    bool m_busy = false;     // OCR 在途标记（共享服务回包归属校验，防串）
    bool m_scanBusy = false; // worker 清理/扫描在途（任务不堆叠）
    QString m_pendingPng;    // 在途回包归属的 PNG 路径
    int m_lastPruneDay = -1; // 每日一轮清理的当日标记
};

} // namespace goodybox
