#pragma once

#include <QChar>
#include <QObject>
#include <QString>
#include <QVector>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "FileIndex.h"
#include "UsnJournal.h"

namespace goodybox {

namespace search_detail {
// 卷状态（原 SearchEngine 私有嵌套类；搬到命名空间作用域，供公开纯函数
// reconcileVolumes 的签名与单测直接使用）
struct VolumeState
{
    QChar drive;                 // 'C'
    QString rootPrefix;          // "C:/"
    quint64 serial = 0;          // 卷序列号（快照签名）
    quint64 usn = 0;             // 已应用到的 USN 游标
    quint64 journalId = 0;       // 快照来源的日志 ID（校验用；兼容模式恒 0）
    FileIndex index;
    std::unique_ptr<UsnJournal> journal; // 常驻句柄（监视期复用）
    bool ready = false;          // 索引就绪（建好或快照 + 增量追平）
    bool noUsn = false;          // 不可索引（非 NTFS/卷真不可读），60s 重试
    bool degraded = false;       // 兼容模式（T-093 真机：卷句柄非管理员被拒，
                                 // 目录游走建索引，无实时增量，快照日抛重建）
    bool dirty = false;          // 索引自上次落盘后有变化（落盘只写脏卷）
};
} // namespace search_detail

// ============================================================
// SearchEngine：全盘秒搜引擎（T-093）。单个 worker 线程串行处理全部重活：
//   扫盘 → 逐卷就绪（快照加载 + USN 追增量，失配则 $MFT 直读重建）
//   → 常驻监视（400ms 拉日志增量 / 15s 防抖落盘 / 60s 重扫盘位）
//   → 顺带串行执行搜索任务（部分就绪的索引也可查）。
// 索引数据只在 worker 线程触碰，零锁竞态；结果以不可变 QVector 经 Qt 队列
// 信号投递回 UI。GUI 线程零磁盘 IO（性能红线，docs/handover.md）。
// 非 NTFS 卷不索引，状态行提示（需求单代决）。
// ============================================================
class SearchEngine : public QObject
{
    Q_OBJECT
public:
    explicit SearchEngine(QObject *parent = nullptr);
    ~SearchEngine() override; // stop() 兜底

    // snapshotDir 由调用方在主线程取好传入（Paths 仅主线程安全的口径）；
    // start 幂等（重复调用忽略）
    void start(const QString &snapshotDir);
    void stop(); // 置停旗 + 唤醒 + join；幂等

    // 异步搜索：返回任务 id（searchFinished 按 id 对账，过期结果由 UI 丢弃）。
    // 新任务入队即清空旧队列（连打场景只跑最新一条）
    quint64 asyncSearch(const QString &queryText, int limit);

    // 请求全量重建（T-097 设置页「重建索引」）：置原子旗并唤醒 worker——
    // 下一拍删除全部快照文件并重置各卷，走常规构建路径（USN 卷重枚举、
    // 兼容模式卷重游走）。线程安全，重复请求幂等
    void requestRebuildAll();

    // 最近一条状态行文本（窗口创建晚于引擎首条状态时不丢帧）
    QString currentStatus() const;

    // 盘位对账（纯函数，单测直测）。found = 本次扫到的可索引卷（盘符 + 卷序列号）。
    // 旧表里的卷仍在线：保留索引与就绪态、刷新序列号、清 noUsn 旗（上一轮判
    // 不可索引的卷借重扫重试，瞬时失败自愈）；消失的卷丢弃；新卷以空白状态追加；
    // 结果顺序随 found
    static void reconcileVolumes(std::vector<search_detail::VolumeState> &volumes,
                                 const std::vector<std::pair<QChar, quint64>> &found);

signals:
    void statusChanged(const QString &status); // 迷你框底部状态行
    void searchFinished(quint64 jobId, const QVector<FileSearchResult> &results,
                        qint64 totalMatches, qint64 elapsedMs, bool sizeTruncated);

private:
    // VolumeState 在 search_detail 命名空间（见上）：reconcileVolumes 公开
    // 签名与单测要用，类内以别名沿用旧名，其余代码零改动
    using VolumeState = search_detail::VolumeState;

    void workerLoop();
    void scanDrives();               // 盘位对齐 m_volumes（增/删/保留既有状态）
    void loadOrBuild(VolumeState &vol);      // 分派：USN 全速通道 / 兼容模式
    void loadOrBuildUsn(VolumeState &vol);   // $MFT 直读 + 快照 + USN 增量（原路径）
    void loadOrBuildWalk(VolumeState &vol);  // 兼容模式：目录游走 + 快照日抛（T-093）
    bool applyVolumeDelta(VolumeState &vol); // 返回索引是否确有变化
    bool persistVolume(VolumeState &vol);    // 返回是否写成功（失败可见、不清 dirty）
    void persistDirtyVolumes();
    void emitSummary();
    void drainSearches();
    void runSearch(const QString &queryText, quint64 jobId, int limit);
    QString snapshotPath(QChar drive) const;

    QString m_snapshotDir;
    // std::vector 非 QVector：VolumeState 持 unique_ptr<UsnJournal>（move-only），
    // QVector 扩容要求可拷贝
    std::vector<VolumeState> m_volumes; // 仅 worker 线程触碰
    QString m_status;                // 最近状态行（m_mutex 保护，主线程读）
    bool m_building = false;         // 有卷在构建中（状态行前缀）

    mutable std::mutex m_mutex; // currentStatus() 为 const 读，须可从 const 锁
    std::condition_variable m_cv;
    struct PendingSearch
    {
        quint64 jobId;
        QString text;
        int limit;
    };
    std::deque<PendingSearch> m_queue;
    quint64 m_nextJobId = 1;
    std::atomic_bool m_stopFlag{false}; // 原子：worker 线程在循环里无锁读（workerLoop
        // 的 if (m_stopFlag) 与卷循环内检查），stop()/asyncSearch 持锁写——普通
        // bool 跨线程读写构成数据竞争。行为无变化
    std::atomic_bool m_rebuildReq{false}; // 重建请求旗（requestRebuildAll 置位）

    std::thread m_thread;
    bool m_started = false;
};

} // namespace goodybox
