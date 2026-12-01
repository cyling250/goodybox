#include "SearchEngine.h"

#include "SearchQuery.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QtGlobal>

#include <algorithm>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace poptools {

namespace {
// 监视节拍（worker 主循环）：400ms 拉增量在「实时」与 CPU 空转间取中
//（Everything 亦为轮询式）；落盘防抖 15s；盘位重扫 60s（热插/新分区跟进）
constexpr int kMonitorMs = 400;
constexpr qint64 kPersistDebounceMs = 15000;
constexpr qint64 kDriveRescanMs = 60000;
// size: 过滤的懒 stat 上限（未知尺寸条目的兜底扫描规模）
constexpr int kSizeStatCap = 5000;

QString formatCount(quint64 n)
{
    return QLocale().toString(qulonglong(n));
}
} // namespace

SearchEngine::SearchEngine(QObject *parent)
    : QObject(parent)
{
    // 跨线程队列信号参数（QVector<FileSearchResult>）的元类型注册：
    // moc 已从信号签名自动登记，这里显式兜底一次防 queued 投递类型缺失
    qRegisterMetaType<QVector<poptools::FileSearchResult>>(
        "QVector<poptools::FileSearchResult>");
}

SearchEngine::~SearchEngine()
{
    stop();
}

void SearchEngine::start(const QString &snapshotDir)
{
    if (m_started)
        return;
    m_snapshotDir = snapshotDir;
    m_started = true;
    m_thread = std::thread([this] { workerLoop(); });
}

void SearchEngine::stop()
{
    if (!m_started)
        return;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_stopFlag = true;
    }
    m_cv.notify_all();
    if (m_thread.joinable())
        m_thread.join();
    m_started = false;
}

QString SearchEngine::currentStatus() const
{
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_status;
}

quint64 SearchEngine::asyncSearch(const QString &queryText, int limit)
{
    quint64 id = 0;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_queue.clear(); // 连打只跑最新：旧任务的结果已无展示价值
        id = m_nextJobId++;
        m_queue.push_back({id, queryText, limit});
        m_stopFlag = false; // 防御：stop 后不再有 UI 调用，纯兜底
    }
    m_cv.notify_all();
    return id;
}

void SearchEngine::requestRebuildAll()
{
    m_rebuildReq = true;
    m_cv.notify_all();
}

QString SearchEngine::snapshotPath(QChar drive) const
{
    return m_snapshotDir + QStringLiteral("/%1.idx").arg(drive);
}

// ---- worker 主循环 ----

void SearchEngine::workerLoop()
{
    QDir().mkpath(m_snapshotDir);
    scanDrives();
    emitSummary();
    qint64 lastPersist = 0;
    qint64 lastDriveScan = QDateTime::currentMSecsSinceEpoch();
    for (;;) {
        drainSearches(); // 建索引期间也响应查询（部分索引可查）
        if (m_stopFlag)
            return;
        if (m_rebuildReq.exchange(false)) {
            // 设置页「重建索引」（T-097）：清快照文件 + 全卷重置，走常规
            // 构建路径（USN 卷重枚举、兼容模式卷重游走）
            const QStringList idxFiles =
                QDir(m_snapshotDir).entryList({QStringLiteral("*.idx")}, QDir::Files);
            for (const QString &f : idxFiles)
                QFile::remove(m_snapshotDir + QLatin1Char('/') + f);
            for (VolumeState &vol : m_volumes) {
                vol.ready = false;
                vol.index.clear();
            }
            {
                std::lock_guard<std::mutex> lk(m_mutex);
                m_status = QStringLiteral("索引重建中…（已清快照，重扫全部卷）");
                emit statusChanged(m_status);
            }
        }
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        bool busy = false;
        bool anyMutated = false;
        bool allSettled = true;
        for (VolumeState &vol : m_volumes) {
            if (m_stopFlag)
                return;
            if (vol.ready) {
                anyMutated |= applyVolumeDelta(vol); // 增量 + 过期重建（含状态行）
            } else if (!vol.noUsn) {
                busy = true;
                allSettled = false;
                loadOrBuild(vol);
            } else {
                allSettled = false;
            }
        }
        m_building = busy; // 状态行前缀口径：本轮还有卷在构建
        if (anyMutated && now - lastPersist >= kPersistDebounceMs) {
            persistReadyVolumes();
            lastPersist = now;
        }
        if (!allSettled) {
            // 构建期高频空转不好：小睡后继续（构建本身是长操作，自然节流）
            std::unique_lock<std::mutex> lk(m_mutex);
            m_cv.wait_for(lk, std::chrono::milliseconds(50),
                          [this] { return m_stopFlag; });
            continue;
        }
        if (now - lastDriveScan >= kDriveRescanMs) {
            scanDrives(); // 新盘热插/卷格式化跟进（noUsn 卷借机重试）
            lastDriveScan = now;
            emitSummary();
        }
        std::unique_lock<std::mutex> lk(m_mutex);
        m_cv.wait_for(lk, std::chrono::milliseconds(kMonitorMs), [this] {
            return m_stopFlag || !m_queue.empty();
        });
    }
}

void SearchEngine::scanDrives()
{
#ifdef Q_OS_WIN
    const quint32 mask = GetLogicalDrives();
    std::vector<VolumeState> next;
    QStringList skipped;
    next.reserve(4);
    for (int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i)))
            continue;
        const QChar drive = QChar::fromLatin1(char('A' + i));
        VolumeState *old = nullptr;
        for (VolumeState &v : m_volumes)
            if (v.drive == drive) {
                old = &v;
                break;
            }
        quint64 serial = 0;
        if (!UsnJournal::isIndexableVolume(drive, &serial)) {
            skipped << drive; // FAT32/exFAT/网络盘/光驱：不索引（需求单代决）
            continue;
        }
        if (old) {
            VolumeState carry = std::move(*old);
            carry.serial = serial; // 序列号变更（重格式化）→ 快照自然失配重建
            next.push_back(std::move(carry));
        } else {
            VolumeState v;
            v.drive = drive;
            v.rootPrefix = drive + QStringLiteral(":/");
            v.serial = serial;
            next.push_back(std::move(v));
        }
    }
    m_volumes = std::move(next);
    if (!skipped.isEmpty()) {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status = QStringLiteral("未索引（非 NTFS 卷）：%1").arg(skipped.join(u" "));
        emit statusChanged(m_status);
    }
#endif
}

void SearchEngine::loadOrBuild(VolumeState &vol)
{
    // ---- 分派：USN 全速通道 / 兼容模式（T-093 真机：本机 C/D/E/F 卷句柄
    //      非管理员 CreateFileW 直接 ACCESS_DENIED——BitLocker/策略类门槛，
    //      USN 全链路不可用，走目录游走兜底，Everything 对非 USN 卷同思路）----
    if (!vol.journal)
        vol.journal = std::make_unique<UsnJournal>();
    if (vol.journal->isOpen() || vol.journal->open(vol.drive)) {
        loadOrBuildUsn(vol);
        return;
    }
    loadOrBuildWalk(vol);
}

// ---- USN 全速通道（原路径：快照 + $MFT 直读 + 实时增量）----

void SearchEngine::loadOrBuildUsn(VolumeState &vol)
{
    if (!vol.journal->isOpen()) { // 分派后理论上必开；纯防御
        vol.noUsn = true;
        return;
    }

    // 快照加载 + 卷签名校验（serial + journalId + 游标未越过最低有效位）
    {
        QChar dl;
        quint64 serial = 0, jid = 0, us = 0;
        FileIndex loaded;
        if (loaded.load(snapshotPath(vol.drive), &dl, &serial, &jid, &us)
            && serial == vol.serial && jid == vol.journal->journalId()
            && us >= vol.journal->lowestValidUsn()) {
            vol.index = std::move(loaded);
            vol.usn = us;
            applyVolumeDelta(vol); // 关机/离线期间的积压变更补账
            {
                std::lock_guard<std::mutex> lk(m_mutex);
                m_status = QStringLiteral("卷 %1: 快照已载入（%2 个文件）")
                               .arg(vol.drive, formatCount(quint64(vol.index.count())));
                emit statusChanged(m_status);
            }
            vol.ready = true;
            persistVolume(vol);
            emitSummary();
            return;
        }
    }

    // 全量重建：$MFT 直读（FSCTL 枚举为内部降级）
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status = QStringLiteral("正在建立索引 %1: …").arg(vol.drive);
        emit statusChanged(m_status);
    }
    const quint64 usnStart = vol.journal->nextUsn(); // 枚举起点（补账游标）
    const QChar drive = vol.drive;
    const bool ok = vol.journal->enumerateAll(vol.index, [this, drive](int n) {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status = QStringLiteral("正在建立索引 %1: %2 个文件…").arg(drive, formatCount(quint64(n)));
        emit statusChanged(m_status);
    });
    if (!ok) {
        vol.noUsn = true;
        vol.index.clear();
        {
            std::lock_guard<std::mutex> lk(m_mutex);
            m_status = QStringLiteral("卷 %1: 索引失败（权限/卷状态异常）").arg(vol.drive);
            emit statusChanged(m_status);
        }
        return;
    }
    vol.usn = usnStart;
    applyVolumeDelta(vol); // 枚举期间的变更补账（枚举 → 游标间的窗口）
    vol.ready = true;
    persistVolume(vol);
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status = QStringLiteral("卷 %1: 索引完成（%2 个文件）")
                       .arg(vol.drive, formatCount(quint64(vol.index.count())));
        emit statusChanged(m_status);
    }
    emitSummary();
}

// ---- 兼容模式（T-093 真机：卷句柄被拒 → 目录游走建索引，无实时增量）----

void SearchEngine::loadOrBuildWalk(VolumeState &vol)
{
    vol.degraded = true;
    vol.journal.reset(); // 句柄被拒，弃常驻对象
    vol.usn = 0;
    vol.journalId = 0;
    // 无增量通道，快照保鲜策略 =「serial 匹配 + 24h 内复用，否则整卷游走重建」；
    // 快照头 journalId=0 是兼容模式标记（与 USN 快照互斥，权限变化时自然失配重建）
    const QString snap = snapshotPath(vol.drive);
    const QFileInfo snapInfo(snap);
    const bool fresh = snapInfo.exists()
                       && snapInfo.lastModified().daysTo(QDateTime::currentDateTime()) < 1;
    if (fresh) {
        QChar dl;
        quint64 serial = 0, jid = 0, us = 0;
        FileIndex loaded;
        if (loaded.load(snap, &dl, &serial, &jid, &us) && serial == vol.serial
            && jid == 0) {
            vol.index = std::move(loaded);
            vol.ready = true;
            {
                std::lock_guard<std::mutex> lk(m_mutex);
                m_status = QStringLiteral("卷 %1: 兼容模式快照已载入（%2 个文件；"
                                          "无实时更新，明日重启自动重建）")
                               .arg(vol.drive, formatCount(quint64(vol.index.count())));
                emit statusChanged(m_status);
            }
            emitSummary();
            return;
        }
    }
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status = QStringLiteral("正在建立索引 %1:（兼容模式，稍慢）…").arg(vol.drive);
        emit statusChanged(m_status);
    }
    const QChar drive = vol.drive;
    const bool ok = UsnJournal::enumerateByWalk(vol.drive, vol.index,
                                                [this, drive](int n) {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status = QStringLiteral("正在建立索引 %1:（兼容模式）%2 个文件…")
                       .arg(drive, formatCount(quint64(n)));
        emit statusChanged(m_status);
    });
    if (!ok) { // 根都打不开：卷真不可读，按不可索引处理（60s 重扫重试）
        vol.degraded = false;
        vol.noUsn = true;
        vol.index.clear();
        {
            std::lock_guard<std::mutex> lk(m_mutex);
            m_status = QStringLiteral("卷 %1: 不可访问（权限）").arg(vol.drive);
            emit statusChanged(m_status);
        }
        return;
    }
    vol.ready = true;
    persistVolume(vol);
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status = QStringLiteral("卷 %1: 兼容模式索引完成（%2 个文件；"
                                  "无实时更新，明日重启自动重建）")
                       .arg(vol.drive, formatCount(quint64(vol.index.count())));
        emit statusChanged(m_status);
    }
    emitSummary();
}

// 返回值 = 本轮索引是否确有变化（落盘决策在 workerLoop 统一做 15s 防抖）
bool SearchEngine::applyVolumeDelta(VolumeState &vol)
{
    if (vol.degraded) // 兼容模式：卷句柄被拒，无 USN 可拉（快照日抛保鲜）
        return false;
    if (!vol.journal || !vol.journal->isOpen())
        return false;
    bool needRescan = false, mutated = false;
    if (!vol.journal->applyDelta(vol.index, vol.usn, &needRescan, &mutated) || needRescan) {
        // 快照过期：清索引下一轮重建（worker 循环的 loadOrBuild 分支接手）
        vol.ready = false;
        vol.index.clear();
        {
            std::lock_guard<std::mutex> lk(m_mutex);
            m_status = QStringLiteral("卷 %1: 索引过期，重建中…").arg(vol.drive);
            emit statusChanged(m_status);
        }
        return false;
    }
    return mutated;
}

void SearchEngine::persistVolume(const VolumeState &vol)
{
    if (vol.index.count() == 0)
        return;
    // 兼容模式 journalId 落 0（快照标记）；USN 通道带真实 ID（校验用）
    const quint64 jid = vol.degraded ? quint64(0)
                                     : (vol.journal ? vol.journal->journalId()
                                                    : vol.journalId);
    vol.index.save(snapshotPath(vol.drive), vol.drive, vol.serial, jid, vol.usn);
}

void SearchEngine::persistReadyVolumes()
{
    for (const VolumeState &vol : m_volumes)
        if (vol.ready)
            persistVolume(vol);
}

void SearchEngine::emitSummary()
{
    qint64 files = 0;
    QStringList parts;
    for (const VolumeState &vol : m_volumes)
        if (vol.ready) {
            files += quint64(vol.index.count());
            parts << QStringLiteral("%1:%2").arg(vol.drive,
                                                 formatCount(quint64(vol.index.count())));
        }
    QString s = m_building
                    ? QStringLiteral("索引建立中…（完成后转入实时更新）")
                    : QStringLiteral("已索引 %1 个文件（%2）")
                          .arg(formatCount(quint64(files)), parts.join(u" "));
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status = s;
    }
    emit statusChanged(s);
}

void SearchEngine::drainSearches()
{
    std::deque<PendingSearch> jobs;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        jobs = std::move(m_queue);
        m_queue.clear();
    }
    for (const PendingSearch &j : jobs)
        runSearch(j.text, j.jobId, j.limit);
}

void SearchEngine::runSearch(const QString &queryText, quint64 jobId, int limit)
{
    QElapsedTimer timer;
    timer.start();
    const SearchQuery q = parseSearchQuery(queryText);
    if (!q.ok || q.isEmpty()) {
        emit searchFinished(jobId, {}, 0, 0, false);
        return;
    }
    QVector<FileSearchResult> merged;
    qint64 total = 0;
    bool sizeTruncated = false;
    for (const VolumeState &vol : m_volumes) {
        if (vol.index.count() == 0)
            continue; // 未就绪/空卷跳过（构建期部分索引自然参与）
        const SearchOutcome o = searchFileIndex(vol.index, vol.rootPrefix, q, limit,
                                                kSizeStatCap);
        total += o.totalMatches;
        sizeTruncated = sizeTruncated || o.truncatedBySizeCap;
        merged += o.results;
    }
    std::sort(merged.begin(), merged.end(),
              [](const FileSearchResult &a, const FileSearchResult &b) {
                  return a.path.compare(b.path, Qt::CaseInsensitive) < 0;
              });
    if (merged.size() > limit)
        merged.resize(limit);
    emit searchFinished(jobId, merged, total, timer.elapsed(), sizeTruncated);
}

} // namespace poptools
