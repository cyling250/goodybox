#include "SearchQuery.h"

#include <QElapsedTimer>
#include <QFileInfo>

#include <algorithm>
#include <limits>

namespace goodybox {

namespace {

// 数值 + 单位（b/kb/mb/gb/tb，大小写不限，缺省字节）→ 字节数
bool parseSizeBytes(const QString &spec, qint64 *out)
{
    QString s = spec.trimmed();
    int cut = 0;
    while (cut < s.size() && (s.at(cut).isDigit() || s.at(cut) == QLatin1Char('.')))
        ++cut;
    if (cut == 0)
        return false;
    bool numOk = false;
    const double num = s.left(cut).toDouble(&numOk);
    if (!numOk || num < 0)
        return false;
    const QString unit = s.mid(cut).trimmed().toLower();
    qint64 mul = 1;
    if (unit.isEmpty() || unit == QLatin1String("b"))
        mul = 1;
    else if (unit == QLatin1String("k") || unit == QLatin1String("kb"))
        mul = 1024;
    else if (unit == QLatin1String("m") || unit == QLatin1String("mb"))
        mul = 1024 * 1024;
    else if (unit == QLatin1String("g") || unit == QLatin1String("gb"))
        mul = 1024 * 1024 * 1024;
    else if (unit == QLatin1String("t") || unit == QLatin1String("tb"))
        mul = 1024LL * 1024 * 1024 * 1024;
    else
        return false;
    const double bytes = num * double(mul) + 0.5;
    // 输入经 MCP 工具与搜索框可由外部文本控制：double→qint64 超范围是未定义
    // 行为（inf/nan 也一并在 !(x<y) 里挡住），先在窄化之前拒掉
    if (!(bytes < double(std::numeric_limits<qint64>::max())))
        return false;
    *out = qint64(bytes);
    return true;
}

// size: 值形态：>10mb / >=1k / <100 / <=2k / =5kb / 5kb（=）/ 1mb..10mb
bool parseSizeSpec(const QString &spec, SizeRange *out, QString *error)
{
    QString s = spec.trimmed();
    if (s.isEmpty()) {
        *error = QStringLiteral("size: 缺少数值，如 size:>10mb");
        return false;
    }
    if (s.contains(QLatin1String(".."))) {
        // 多点写法（如 1mb...10mb 多打一个点）会被 split 切出 ".10mb" 这类
        // 尾巴，静默解析成错位区间——除恰好一个分隔点外一律报错
        if (s.count(QLatin1String("..")) != 1) {
            *error = QStringLiteral("size: 区间写法应为 1mb..10mb");
            return false;
        }
        const QStringList parts = s.split(QStringLiteral(".."));
        if (parts.size() != 2) {
            *error = QStringLiteral("size: 区间写法应为 1mb..10mb");
            return false;
        }
        qint64 lo = 0, hi = 0;
        if (!parseSizeBytes(parts.at(0), &lo) || !parseSizeBytes(parts.at(1), &hi)) {
            *error = QStringLiteral("size: 数值/单位不认识（b/kb/mb/gb/tb）");
            return false;
        }
        if (lo > hi)
            std::swap(lo, hi);
        out->minBytes = lo;
        out->maxBytes = hi;
        return true;
    }
    int op = 0; // 0 = 精确/下限缺省，1 = '>'，2 = '>='，3 = '<'，4 = '<='
    if (s.startsWith(QLatin1String(">=")))
        op = 2, s = s.mid(2);
    else if (s.startsWith(QLatin1String("<=")))
        op = 4, s = s.mid(2);
    else if (s.startsWith(QLatin1Char('>')))
        op = 1, s = s.mid(1);
    else if (s.startsWith(QLatin1Char('<')))
        op = 3, s = s.mid(1);
    else if (s.startsWith(QLatin1Char('=')))
        s = s.mid(1);
    qint64 v = 0;
    if (!parseSizeBytes(s, &v)) {
        *error = QStringLiteral("size: 数值/单位不认识（如 >10mb、<1gb、1mb..10mb）");
        return false;
    }
    switch (op) {
    case 1: out->minBytes = v + 1; break; // 严格大于
    case 2: out->minBytes = v; break;
    case 3: out->maxBytes = v - 1; break; // 严格小于
    case 4: out->maxBytes = v; break;
    default: out->minBytes = v; out->maxBytes = v; break;
    }
    return true;
}

} // namespace

SearchQuery parseSearchQuery(const QString &text)
{
    SearchQuery q;
    q.ok = true;
    int i = 0;
    const int n = text.size();
    while (i < n) {
        if (text.at(i).isSpace()) {
            ++i;
            continue;
        }
        // 词内允许成对引号包空格（path:"program files"）
        QString tok;
        while (i < n && !text.at(i).isSpace()) {
            if (text.at(i) == QLatin1Char('"')) {
                ++i; // 开引号
                while (i < n && text.at(i) != QLatin1Char('"'))
                    tok += text.at(i++);
                if (i < n)
                    ++i; // 闭引号
            } else {
                tok += text.at(i++);
            }
        }
        if (tok.isEmpty())
            continue;
        if (tok.startsWith(QStringLiteral("path:"), Qt::CaseInsensitive)) {
            const QString rest = foldLowerName(tok.mid(5).trimmed());
            if (!rest.isEmpty())
                q.pathTerms << rest;
        } else if (tok.startsWith(QStringLiteral("ext:"), Qt::CaseInsensitive)) {
            // ext:png;jpg（分号分组，容忍逗号）；后缀点号剥离，空段忽略
            const QString rest = tok.mid(4);
            for (const QString &raw : rest.split(QChar::fromLatin1(';'),
                                                 Qt::SkipEmptyParts)) {
                for (const QString &raw2 : raw.split(QChar::fromLatin1(','),
                                                     Qt::SkipEmptyParts)) {
                    QString ext = foldLowerName(raw2.trimmed());
                    while (ext.startsWith(QLatin1Char('.')))
                        ext.remove(0, 1);
                    if (!ext.isEmpty())
                        q.exts << ext;
                }
            }
        } else if (tok.startsWith(QStringLiteral("size:"), Qt::CaseInsensitive)) {
            if (!parseSizeSpec(tok.mid(5), &q.size, &q.error)) {
                q.ok = false;
                return q;
            }
        } else {
            q.nameTerms << foldLowerName(tok);
        }
    }
    return q;
}

// 经典两指针通配符（* ? 带回溯）；fastfind/Everything 同一语义
bool wildcardMatch(QStringView subject, QStringView pattern)
{
    qsizetype si = 0, pi = 0;
    qsizetype star = -1, restore = 0;
    while (si < subject.size()) {
        if (pi < pattern.size()
            && (pattern.at(pi) == subject.at(si) || pattern.at(pi) == u'?')) {
            ++si;
            ++pi;
        } else if (pi < pattern.size() && pattern.at(pi) == u'*') {
            star = pi++;
            restore = si;
        } else if (star >= 0) {
            pi = star + 1;
            si = ++restore;
        } else {
            return false;
        }
    }
    while (pi < pattern.size() && pattern.at(pi) == u'*')
        ++pi;
    return pi == pattern.size();
}

SearchOutcome searchFileIndex(const FileIndex &index, const QString &rootPrefix,
                              const SearchQuery &query, int limit, int sizeStatCap)
{
    SearchOutcome out;
    if (query.isEmpty() || index.count() == 0)
        return out;
    // 名词预分桶（子串快路径 / 通配符），最长词优先——先否决效率最高
    struct Term
    {
        QString text;
        bool wildcard = false;
    };
    QVector<Term> terms;
    terms.reserve(query.nameTerms.size());
    for (const QString &t : query.nameTerms)
        terms.append({t, t.contains(QLatin1Char('*')) || t.contains(QLatin1Char('?'))});
    std::stable_sort(terms.begin(), terms.end(), [](const Term &a, const Term &b) {
        return a.text.size() > b.text.size();
    });
    const bool needSize = query.hasSizeFilter();
    QHash<quint64, QString> pathCache;
    int stats = 0;
    for (int i = 0, n = index.count(); i < n; ++i) {
        const QStringView lowName = index.lowerNameView(i);
        bool matched = true;
        for (const Term &t : terms) {
            const QStringView tv(t.text);
            matched = t.wildcard ? wildcardMatch(lowName, tv) : lowName.indexOf(tv) >= 0;
            if (!matched)
                break;
        }
        if (!matched)
            continue;
        if (!query.exts.isEmpty()) {
            const qsizetype dot = lowName.lastIndexOf(u'.');
            if (dot < 0)
                continue;
            const QStringView ext = lowName.mid(dot + 1);
            bool extOk = false;
            for (const QString &e : query.exts)
                if (QStringView(e) == ext) {
                    extOk = true;
                    break;
                }
            if (!extOk)
                continue;
        }
        if (!query.pathTerms.isEmpty()) {
            const QString path = index.pathFor(i, rootPrefix, &pathCache);
            const QString lowPath = path.toLower();
            bool pathOk = true;
            for (const QString &pt : query.pathTerms)
                if (!lowPath.contains(pt)) {
                    pathOk = false;
                    break;
                }
            if (!pathOk)
                continue;
        }
        ++out.totalMatches;
        if (out.results.size() >= limit)
            continue; // 已够数：只做计数，不再 collect/stat
        const FileIndexEntry &e = index.entry(i);
        QString path;
        if (needSize && e.size > 0) {
            // $MFT 直读来源自带尺寸：免 stat 直接判（尺寸可能滞后于增量期
            // 的改动——USN 记录不携带尺寸，属可接受的 v1 近似，注释口径）
            if (!query.size.contains(qint64(e.size)))
                continue;
        } else if (needSize) {
            if (stats >= sizeStatCap) {
                out.truncatedBySizeCap = true;
                continue;
            }
            ++stats;
            if (path.isEmpty())
                path = index.pathFor(i, rootPrefix, &pathCache);
            if (!query.size.contains(QFileInfo(path).size()))
                continue;
        }
        if (path.isEmpty())
            path = index.pathFor(i, rootPrefix, &pathCache);
        out.results.append({path, index.origName(i), e.isDir()});
    }
    std::sort(out.results.begin(), out.results.end(),
              [](const FileSearchResult &a, const FileSearchResult &b) {
                  return a.path.compare(b.path, Qt::CaseInsensitive) < 0;
              });
    return out;
}

} // namespace goodybox
