#pragma once

#include <QChar>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

#include "FileIndex.h"
#include "SearchQuery.h"
#include "UsnJournal.h"

namespace poptools {

// ============================================================
// SnapshotSearcher：MCP server 进程侧的免线程查询器（T-093）。
//
// 主进程 SearchEngine 周期落盘快照；本类按卷惰性加载快照进进程内缓存，
// 每次查询先沿快照 USN 游标追增量（卷在位才追，毫秒级），再跑纯查询——
// 两个进程各自读同一 USN 日志互不干扰（读操作不消费记录）。
// 卷不在位 / 日志失效时原样返回旧快照并在 notes 说明（AI 可读的提示）。
// 非线程安全：MCP handler 在单线程事件循环内调用。
// ============================================================
struct SnapshotSearchOutcome
{
    bool ok = false;
    QString error;                  // !ok 时给协议层的中文错误
    QVector<FileSearchResult> results;
    qint64 totalMatches = 0;
    qint64 elapsedMs = 0;
    QStringList notes;              // 卷级提示（过期快照/不可访问卷等）
};

class SnapshotSearcher
{
public:
    // indexDir：快照目录（调用方按 dataRoot + "/search-index" 传入，
    // 与 Paths::searchIndexDir() 的拼法逐字符一致）
    explicit SnapshotSearcher(QString indexDir);

    SnapshotSearchOutcome search(const SearchQuery &query, int limit);

private:
    struct Vol
    {
        QChar drive;
        quint64 serial = 0;
        quint64 journalId = 0;
        quint64 usn = 0;
        QDateTime loadedAt; // 磁盘快照mtime 晚于此 → 主程序重建过，重载
        FileIndex index;
    };
    QString snapshotPath(QChar drive) const;

    QString m_indexDir;
    QVector<Vol> m_cache;
};

} // namespace poptools
