#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

#include "FileIndex.h"

namespace poptools {

// ============================================================
// 查询解析与纯匹配（T-093 扩展语法子集，用户拍板）：
//   关键词…          文件名子串（多词 AND，大小写不敏感；含 * ? 走通配符）
//   path:目录词      全路径限定（可多次、可加引号带空格）
//   ext:后缀1;后缀2  后缀过滤（; 或 , 分组，可多段）
//   size:>10mb | <1gb | =5kb | 1mb..10mb   大小过滤（b/kb/mb/gb/tb）
// 借鉴 fastfindui 的 matchQuery 词表语义（MIT，见 F:\_refs\usn-search-study\），
// 未引入其取反/类型过滤等扩展——v1 只做需求单圈定的语法。
// ============================================================

// 大小区间（字节）；minBytes<0 = 无下限，maxBytes<0 = 无上限
struct SizeRange
{
    qint64 minBytes = -1;
    qint64 maxBytes = -1;
    bool contains(qint64 v) const
    {
        return (minBytes < 0 || v >= minBytes) && (maxBytes < 0 || v <= maxBytes);
    }
};

struct SearchQuery
{
    bool ok = false;
    QString error;         // !ok 时的中文原因（协议层直接透传）
    QStringList nameTerms; // 文件名词（已折叠小写；空格分隔 AND）
    QStringList pathTerms; // path: 词（已折叠小写）
    QStringList exts;      // ext: 后缀（小写，无点）
    SizeRange size;

    bool isEmpty() const
    {
        return nameTerms.isEmpty() && pathTerms.isEmpty() && exts.isEmpty()
               && size.minBytes < 0 && size.maxBytes < 0;
    }
    bool hasSizeFilter() const { return size.minBytes >= 0 || size.maxBytes >= 0; }
};

// 解析：空串 → ok=true 且 isEmpty()（UI 显示提示态）；size: 语法错 → ok=false
SearchQuery parseSearchQuery(const QString &text);

// 通配符匹配（* ?；两侧须已折叠小写；纯子串场景勿用，走 view.indexOf 快路径）
bool wildcardMatch(QStringView subject, QStringView pattern);

// 纯查询执行：单卷索引 → 结果（路径升序）。size 过滤优先用条目自带尺寸
//（$MFT 直读来源），0 = 未知时懒 stat 兜底，stat 上限 sizeStatCap 个候选，
// 超限放弃并置 truncatedBySizeCap（结果可能不全的显式标记）
struct SearchOutcome
{
    QVector<FileSearchResult> results;
    qint64 totalMatches = 0; // 通过名词/路径/后缀过滤的命中总数（size 截断前口径）
    bool truncatedBySizeCap = false;
};
SearchOutcome searchFileIndex(const FileIndex &index, const QString &rootPrefix,
                              const SearchQuery &query, int limit, int sizeStatCap);

} // namespace poptools
