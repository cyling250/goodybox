#pragma once

#include <QDateTime>
#include <QPixmap>
#include <QPointer>

#include "CaptureContext.h"

class QWidget;

namespace poptools {

// 保存默认文件名（纯逻辑，可单测）：GoodyBox_yyyyMMdd_hhmmss.png。
// 格式串与原内联实现逐字一致（秒级时间戳，无 Windows 非法字符）
inline QString defaultScreenshotPngName(
    const QDateTime &now = QDateTime::currentDateTime())
{
    return QStringLiteral("GoodyBox_%1.png").arg(now.toString("yyyyMMdd_hhmmss"));
}

// ============================================================
// 输出控制器：按物理分辨率裁剪选区并合成标注与草稿
// （保存 / 复制 / 确认共用），提供保存与复制到剪贴板。
//
// 保存异步化（红线 1：PNG 编码禁入主线程）：主线程只做合成、
// 对话框与 QImage 转换，编码 + 写盘进线程池，回包经 QPointer
// 守卫 + invokeMethod(QueuedConnection) 交付（同 PinWindow /
// CaptureHistoryJob 先例）；本对象与 CaptureWindow 同生命周期
// （CaptureWindow 跨会话常驻，销毁仅发生于应用退出）。
// ============================================================
class OutputController : public QObject
{
    Q_OBJECT
public:
    explicit OutputController(CaptureContext *ctx, QObject *parent = nullptr);

    QPixmap render() const;        // 合成结果图（物理分辨率，含标注与草稿）
    void save(QWidget *parent);    // 弹出保存对话框，成功后请求退出
    void copy();                   // 复制到剪贴板并请求退出

private:
    void onSaveDone(bool ok, const QString &path); // worker 回包（主线程队列）

    CaptureContext *m_ctx;
    bool m_saveBusy = false;     // 保存落盘在途标志：在途再触发 save() 一律忽略
    qint64 m_savedScreenKey = 0; // 发起保存时的会话屏幕指纹（m_cap.screen cacheKey）
    QRect m_savedSelection;      // 发起保存时的选区；回包时两者均吻合才退出截图态
    QPointer<QWidget> m_parent;  // 失败提示父窗口（回包时刻仍存活才可用）
};

} // namespace poptools
