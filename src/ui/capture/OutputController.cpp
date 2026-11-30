#include "OutputController.h"

#include "core/monitor/OwnWriteGuard.h" // T-047-CLIP

#include <QPainter>
#include <QFileDialog>
#include <QClipboard>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QMessageBox>
#include <QDateTime>
#include <QThreadPool>
#include <QWidget>

#include "core/annotation/AnnotationPainter.h"

namespace poptools {

OutputController::OutputController(CaptureContext *ctx, QObject *parent)
    : QObject(parent), m_ctx(ctx)
{
}

// 输出为物理分辨率：逻辑选区 → 物理矩形裁剪；标注为选区局部逻辑坐标，
// 通过 scale(k,k) 等比放大（k = 物理宽 / 逻辑宽）。
QPixmap OutputController::render() const
{
    const QRect crop = ScreenCapturer::toPhysicalRect(m_ctx->selectionRect())
                           .translated(-m_ctx->cap->physDesktop.topLeft());
    QPixmap result = m_ctx->cap->screen.copy(crop);
    {
        QPainter p(&result);
        // 单屏/同 DPR 下 kx==ky；混合 DPR 跨屏选区纵/横比例可能不同，
        // 此处仅按 X 轴取比例（已知简化，R1 登记；显示端有 R6-B1a 守卫，
        // 输出端无，罕见配置下标注纵向可能轻微错位）
        const qreal k = qreal(result.width()) / qMax(1, m_ctx->selectionRect().width());
        p.scale(k, k);
        AnnotationPainter::draw(p, m_ctx->canvas->items);
        if (m_ctx->hasDraft && m_ctx->hasDraft())
            m_ctx->paintDraft(p);
    }
    return result;
}

void OutputController::save(QWidget *parent)
{
    // 防重入：上一次保存仍在后台编码落盘时忽略本次触发。原同步实现里
    // save() 阻塞主线程、输入被冻结，本窗口不存在；异步化后选"忽略"
    // 而非弹提示——窗口仅数毫秒~亚秒级，提示反而是新增噪音，忽略后
    // 第一次保存照常完成并退出，语义最贴近现状
    if (m_saveBusy)
        return;
    const QPixmap result = render();
    // 只提供 PNG（无损）格式：截图必须无损画质，不落 JPEG 等有损压缩格式
    const QString defName = defaultScreenshotPngName();
    const QString path = QFileDialog::getSaveFileName(
        parent, "保存截图",
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + "/" + defName,
        "PNG 图片（无损） (*.png)");
    if (path.isEmpty())
        return; // 用户取消对话框 → 留在编辑界面
    // QPixmap 禁止跨线程：主线程先转 QImage（一次像素拷贝），worker 只拿
    // 值副本（img/path），不触碰 m_ctx——在途期间 exitCapture() 清空 m_cap
    // 或用户重选/开新会话均不影响后台落盘
    const QImage img = result.toImage();
    if (img.isNull()) {
        QMessageBox::warning(parent, "保存失败", "无法保存截图到所选路径。\n\n路径: " + path);
        return; // 与原 result.save(path) 失败路径等价，留在编辑界面
    }
    // 会话指纹：成功回包仅在"仍是发起保存的那次会话且选区未动"时才退出截图态
    m_saveBusy = true;
    m_savedScreenKey = m_ctx->cap ? m_ctx->cap->screen.cacheKey() : 0;
    m_savedSelection = m_ctx->selectionRect();
    m_parent = parent;
    QPointer<OutputController> self(this);
    QThreadPool::globalInstance()->start([img, path, self] {
        // 格式参数刻意不给（与原 result.save(path) 一致）：按用户所选文件名
        // 后缀推断，对话框默认 .png；用户自填其他后缀时行为不变
        const bool ok = img.save(path); // PNG 编码 + 写盘（红线 1：禁入主线程）
        if (!self)
            return; // 控制器已亡（应用退出）：结果整包丢弃（CaptureHistoryJob 先例）
        QMetaObject::invokeMethod(self.data(), [self, ok, path] {
            if (self)
                self->onSaveDone(ok, path);
        }, Qt::QueuedConnection);
    });
}

void OutputController::onSaveDone(bool ok, const QString &path)
{
    m_saveBusy = false;
    if (!ok) {
        // 失败提示保持原文案；无论会话是否还在都弹出（原同步实现中失败
        // 必然当场提示，异步化后用户即便已 ESC 退出也不吞掉失败信息）
        QMessageBox::warning(m_parent.data(), "保存失败",
                             "无法保存截图到所选路径。\n\n路径: " + path);
        return; // 保存失败，留在编辑界面
    }
    // 保存成功 → 退出截图界面（显式操作才退出，防误触）。原同步实现里
    // 用户在对话框确认到保存完成之间没有输入窗口；异步化后在途期间可能
    // ESC 退出 / 重选 / 开新一轮截图，此时回包不得接管当前界面：
    // 会话指纹不符则只落盘、不退出（exitCapture 已清空 m_cap → 指纹必不符）
    const bool sameSession = m_ctx->cap && !m_ctx->cap->screen.isNull()
        && m_ctx->cap->screen.cacheKey() == m_savedScreenKey
        && m_ctx->selectionRect() == m_savedSelection;
    if (sameSession)
        m_ctx->exitRequested();
}

void OutputController::copy()
{
    QGuiApplication::clipboard()->setPixmap(render());
    OwnWriteGuard::noteSelfWrite(); // T-047-CLIP：自写排除，监控流跳过本条
    m_ctx->exitRequested(); // 复制后退出截图界面（显式操作才退出，防误触）
}

} // namespace poptools
