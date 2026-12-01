#include "SnapshotSearcher.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>

#include <algorithm>

namespace poptools {

SnapshotSearcher::SnapshotSearcher(QString indexDir)
    : m_indexDir(std::move(indexDir))
{
}

QString SnapshotSearcher::snapshotPath(QChar drive) const
{
    return m_indexDir + QStringLiteral("/%1.idx").arg(drive);
}

SnapshotSearchOutcome SnapshotSearcher::search(const SearchQuery &query, int limit)
{
    SnapshotSearchOutcome out;
    QElapsedTimer timer;
    timer.start();
    const QStringList files =
        QDir(m_indexDir).entryList({QStringLiteral("*.idx")}, QDir::Files, QDir::Name);
    if (files.isEmpty()) {
        out.error = QStringLiteral(
            "索引快照不存在——全盘索引尚未建立。请启动 GoodyBox 主程序并等待"
            "状态行显示索引完成（首次约十几秒，此后随启动秒加载）。");
        return out;
    }
    for (const QString &fn : files) {
        const QChar drive = fn.at(0).toUpper();
        const QString path = snapshotPath(drive);
        Vol *vol = nullptr;
        for (Vol &v : m_cache)
            if (v.drive == drive) {
                vol = &v;
                break;
            }
        // 磁盘快照比缓存新（主程序重建/换卷）→ 弃缓存重载
        if (vol && QFileInfo(path).lastModified() > vol->loadedAt)
            vol = nullptr;
        if (!vol) {
            Vol v;
            QChar dl;
            if (!v.index.load(path, &dl, &v.serial, &v.journalId, &v.usn)) {
                out.notes << QStringLiteral("卷 %1: 快照损坏已跳过").arg(drive);
                continue;
            }
            v.drive = dl;
            v.loadedAt = QFileInfo(path).lastModified();
            m_cache.append(std::move(v));
            vol = &m_cache.last();
        }
        // 追增量：卷在位且日志连续才追；失配原样用旧快照 + notes 说明
        UsnJournal ju;
        if (ju.open(drive)) {
            if (ju.journalId() == vol->journalId && vol->usn >= ju.lowestValidUsn()) {
                bool needRescan = false, mutated = false;
                ju.applyDelta(vol->index, vol->usn, &needRescan, &mutated);
                if (needRescan)
                    out.notes << QStringLiteral(
                        "卷 %1: 索引过期，结果可能不全（建议打开 GoodyBox 让其重建索引）")
                                     .arg(drive);
            } else {
                out.notes << QStringLiteral(
                    "卷 %1: 索引已过期，结果可能陈旧").arg(drive);
            }
        } else {
            out.notes << QStringLiteral(
                "卷 %1: 当前不可访问，按最近一次快照返回").arg(drive);
        }
        if (vol->index.count() == 0)
            continue;
        const SearchOutcome o =
            searchFileIndex(vol->index, vol->drive + QStringLiteral(":/"), query,
                            limit, 5000);
        out.totalMatches += o.totalMatches;
        out.results += o.results;
        if (o.truncatedBySizeCap)
            out.notes << QStringLiteral("卷 %1: size 过滤扫描达上限，结果可能不全")
                                     .arg(drive);
    }
    std::sort(out.results.begin(), out.results.end(),
              [](const FileSearchResult &a, const FileSearchResult &b) {
                  return a.path.compare(b.path, Qt::CaseInsensitive) < 0;
              });
    if (out.results.size() > limit)
        out.results.resize(limit);
    out.elapsedMs = timer.elapsed();
    out.ok = true;
    return out;
}

} // namespace poptools
