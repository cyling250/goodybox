#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>
#include <functional>

namespace goodybox {

// ============================================================
// 收纳盒图标服务（复刻 T-054 清零前 core/box/IconExtractor 的成熟路线）：
// SHGetFileInfoW(SHGFI_SYSICONINDEX) → SHGetImageList(SHIL_JUMBO) →
// IImageList::GetIcon(ILD_TRANSPARENT)，回退 32px 大图标；HICON →
// GetIconInfo + GetDIBits 读 32bpp BGRA → ARGB32_Premultiplied（半透明
// 图标直接混合进共享位图，不预乘会发黑）。
// 红线 1：提取禁入主线程——QThreadPool 后台提取，回主线程入缓存。
// ============================================================
class IconService : public QObject
{
    Q_OBJECT
public:
    explicit IconService(QObject *parent = nullptr);

    // 请求图标（异步）：命中缓存立即同步回调；否则线程池提取后回主线程。
    // cb(target, image)：image 空表示提取失败（调用方画占位块）。
    // 失败也入缓存（负缓存）——否则渲染→请求→失败→重绘死循环会饿死主线程
    void requestIcon(const QString &target,
                     std::function<void(const QString &, const QImage &)> cb);

    // 渲染前查缓存：contains() 为 false = 从未请求（可 requestIcon）；true = 已请求
    //（含失败负缓存——requestIcon 不再重复提取，渲染画占位块）
    bool contains(const QString &target) const { return m_cache.contains(target); }

    // 只保留 paths 中的缓存条目（含负缓存），其余移除——消费方裁剪二级缓存时
    // 同步收口，防会话内存线性增长与「被裁条目重现后永画占位块」（回调不再来）
    void retainOnly(const QSet<QString> &paths);

    // 提取线程函数（公开供单测直测：同步、阻塞、自带 COM 初始化）
    static QImage extractIcon(const QString &target);

    // 图标 alpha 兜底（hiconToImage 抽纯，R3-3 T4，单测直测）：全图 alpha=0
    // 的图标整体不透明化（|= 0xFF000000），防透明通道缺失的老图标全隐身；
    // 任一像素 alpha>0 则整图原样保留（真半透明语义不动——P2-1「半透明发黑」
    // 教训的姊妹坑：要兜的是全零 alpha，不是抹掉半透明）。img 须为 32 位格式
    static void normalizeIconAlpha(QImage &img);

private:
    QHash<QString, QImage> m_cache; // 主线程唯一访问（worker 只回传不入表）
    QSet<QString> m_inFlight;
};

} // namespace goodybox
