#pragma once

#include <QObject>
#include <QPoint>
#include <QRect>
#include <QThread>

namespace goodybox {

// ============================================================
// 智能框选矩形探测器：查询鼠标所在点的「元素级」矩形（窗口内
// 输入框 / 按钮 / 面板 / 列表项…），供截图预选高亮。
//
// 三层来源，取包含查询点的最小矩形：
//   1) 顶层窗口：EnumWindows 按 Z 序几何命中 + DWM 扩展边界
//      （剔除 Win10 不可见 resize 边框与 cloaked 不可见窗口）
//   2) 原生子控件：EnumChildWindows 找包含点的最小可见子窗口
//   3) UIA 控件树：从顶层窗口元素沿 ControlView 下行，只走包含
//      点的分支，取最深元素的 BoundingRectangle——覆盖浏览器 /
//      Electron / WPF / Qt 等无子 HWND 的现代界面元素
//
// 关键约束：截图时全屏覆盖层挡住一切，任何「命中测试」类 API
// （WindowFromPoint / IUIAutomation::ElementFromPoint）只会命中
// 覆盖层自身，因此全程只用「枚举 + 几何包含」判定；UIA 从目标
// 窗口句柄走树，而非从桌面按点查。UIA 元素最小粒度为控件 / 文本
// 行，结构上不会出现文字笔画闭合区域（字母环）这类误选。
//
// 坐标约定（与 ScreenCapturer 一致）：
//   物理全局 = 逻辑全局 × 所在屏 dpr；查询用物理坐标，结果由
//   提交时的 dpr 换回逻辑全局矩形。
//
// 线程模型：内部常驻工作线程（COM STA + IUIAutomation 会话）。
// submit() 线程安全，忙时只保留最新查询（latest-wins），完成后
// 自动补查；结果经 found() 信号（队列连接）回到调用方线程。
// UIA COM 调用无超时 API，目标进程挂起时可阻塞 worker：析构 join
// 上限 2s，超时放弃（worker/QThread 有意泄漏），不挂死整体退出。
// 非 Windows 平台查询返回空矩形。
// ============================================================
class SmartRectDetector : public QObject
{
    Q_OBJECT
public:
    explicit SmartRectDetector(QObject *parent = nullptr);
    ~SmartRectDetector() override;

    // 提交一次查询（线程安全）。physPos 为物理全局坐标，dpr 为该点
    // 所在屏的缩放比（结果矩形换回逻辑坐标时使用），gen 为捕获代次
    // （过期结果由调用方丢弃），excludeHwnd 为需排除的窗口（截图覆盖层）。
    void submit(const QPoint &physPos, qreal dpr, quint64 gen, void *excludeHwnd);

signals:
    // 一轮检测完成（自工作线程发出）：logicalRect 为逻辑全局矩形，
    // 空矩形表示该点无可识别目标
    void found(quint64 gen, const QRect &logicalRect);

private:
    class Worker;
    Worker *m_worker = nullptr;
    // T-047-FIX(P2-2)（UiaTextReader 同款）：堆上无 parent——值成员在线程
    // 运行中被析构会连带销毁运行中的 QThread（崩溃）；等待超时即整体泄漏
    QThread *m_thread = nullptr;
};

// ---- 抽纯决策/纯函数（D3 测试保护网）：矩形有效性/几何包含判定、
// ---- latest-wins 代次契约与检测结果的裁剪换算。纯标量逻辑、无任何系统
// ---- 调用；类内匿名辅助函数委托调用，行为与调用点零变化。用例见
// ---- tests/domain_capture_history.cpp

// 有效矩形：宽高均为正（不能用面积>0 判断——invalidRect {0,0,-1,-1} 的
// "负×负"面积为正，恰是本判定要拦的退化矩形）
inline bool smartRectValid(int left, int top, int right, int bottom)
{
    return right > left && bottom > top;
}

// 几何包含：右、下边界开区间（点恰在边界不算包含，相邻矩形不互吞）
inline bool smartRectContains(int left, int top, int right, int bottom, int x, int y)
{
    return x >= left && x < right && y >= top && y < bottom;
}

// latest-wins 代次契约（抽纯）：检测结果代次与当前捕获代次不等 → 过期丢弃。
// latest-wins 本体是 Worker::submit 的无条件覆盖（无分支可抽）；过期丢弃的
// 相等比较由消费方经本谓词执行（CaptureWindow onSmartFound 已接线，D4），
// 判定口径单点维护，直测与生产同源
inline bool smartRectResultStale(quint64 resultGen, quint64 currentGen)
{
    return resultGen != currentGen;
}

// 纯函数（位置校验换算）：检测结果矩形先裁剪到顶层窗口可见范围（滚动容器
// 等虚拟布局矩形可能伸出屏幕外），再按「物理 = 逻辑 × 所在屏 dpr」换回
// 逻辑全局矩形；dpr<=0 兜底 1.0（异常屏参不产生缩放爆炸），qRound 四舍五入
QRect smartRectLogicalFromPhysical(int left, int top, int right, int bottom,
                                   int frameLeft, int frameTop,
                                   int frameRight, int frameBottom, qreal dpr);

} // namespace goodybox
