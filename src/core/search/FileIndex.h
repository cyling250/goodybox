#pragma once

#include <QHash>
#include <QMetaType>
#include <QString>
#include <QStringView>
#include <QVector>
#include <QtGlobal>

namespace goodybox {

// ============================================================
// FileIndex：单个 NTFS 卷的内存文件索引（T-093 Everything 式全盘秒搜）。
//
// Everything 原理的最小实现：每个文件只存「文件名（原样 + 小写折叠两份）+
// 父目录 FRN」，完整路径用时沿父链回溯拼出——子树整体搬移时 NTFS 只给被
// 移动目录自身发 RENAME 记录，后代条目零更新（路径是派生数据，天然正确）。
// 小写池是秒搜的关键：查询词折叠一次，对整个池做纯内存子串匹配。
//
// 条目删除采用 swap-with-last（下标不稳定），外部一律以 FRN 定位。
// 文件名池只增不减（删除不回收槽位），全量重建时一并回收——增量的
// 改名/重建名字长度可能变化，追加新槽代价最小。
// ============================================================

struct FileIndexEntry
{
    quint64 frn = 0;       // MFT 记录号（低 48 位口径，与 USN 记录对齐）
    quint64 parentFrn = 0; // 父目录 FRN；卷根目录 = 自身（回溯终止条件）
    quint64 size = 0;      // 字节数（$MFT 直读来源）；0 = 尺寸未知（USN 增量
                           // 记录不带尺寸），size: 过滤时懒 stat 兜底
    quint32 nameOff = 0;   // 原样名在 m_origPool 中的偏移（char16 单位）
    quint32 lowOff = 0;    // 小写名在 m_lowerPool 中的偏移
    quint32 nameLen = 0;   // 原样名字符数
    quint32 lowLen = 0;    // 小写名字符数（非 ASCII 折叠可能变长，故独立）
    quint32 attrs = 0;     // FILE_ATTRIBUTE_*
    quint32 pad = 0;       // 补齐 48 字节（持久化裸拷贝布局依赖）

    static constexpr quint32 kAttrDirectory = 0x10; // FILE_ATTRIBUTE_DIRECTORY
    bool isDir() const { return attrs & kAttrDirectory; }
};
static_assert(sizeof(FileIndexEntry) == 48, "快照裸拷贝布局依赖 48 字节无填充");

// 搜索结果（引擎 / 快照查询器 / 单测共用）
struct FileSearchResult
{
    QString path; // 完整路径（正斜杠，如 C:/Windows/explorer.exe）
    QString name; // 原样大小写文件名
    bool isDir = false;
};

// 名字小写折叠：ASCII 快路径，含非 ASCII 整名 toLower。建索引（upsert）
// 与查询解析（parseSearchQuery）必须走同一函数，两侧口径绝不漂移
QString foldLowerName(const QString &name);

class FileIndex
{
public:
    // ---- 构建（全量枚举与 USN 增量共用入口；折叠在内部完成）----
    // size 仅 $MFT 直读来源携带；0 = 尺寸未知，已存尺寸不被 0 覆盖
    void upsert(quint64 frn, quint64 parentFrn, const QString &name, quint32 attrs,
                quint64 size = 0);
    void removeByFrn(quint64 frn);
    void clear();

    int count() const { return m_entries.size(); }

    int indexOfFrn(quint64 frn) const { return m_byFrn.value(frn, -1); }
    const FileIndexEntry &entry(int idx) const { return m_entries.at(idx); }

    // 小写名视图（匹配热路径，零拷贝）
    QStringView lowerNameView(int idx) const
    {
        const FileIndexEntry &e = m_entries.at(idx);
        return QStringView(m_lowerPool.constData() + e.lowOff, qsizetype(e.lowLen));
    }
    // 原样名（结果展示用）
    QString origName(int idx) const
    {
        const FileIndexEntry &e = m_entries.at(idx);
        return QString::fromRawData(reinterpret_cast<const QChar *>(
                                        m_origPool.constData() + e.nameOff),
                                    qsizetype(e.nameLen));
    }

    // 沿父链回溯完整路径（rootPrefix 如 "C:/"；卷根自身名字不计入）。
    // pathCache：同批查询共享的 FRN→卷内相对路径 记忆（父链高度复用）；
    // 父项缺失（删除批次未追平的瞬态）以 "(?)" 占位不中断
    QString pathFor(int entryIdx, const QString &rootPrefix,
                    QHash<quint64, QString> *pathCache = nullptr) const;

    // ---- 持久化快照（T-093 用户拍板「索引持久化」）----
    // 卷签名（drive/serial/journalId/usn 游标）写入头部；原子写（QSaveFile）
    bool save(const QString &filePath, QChar drive, quint64 volumeSerial,
              quint64 journalId, quint64 usn, QString *error = nullptr) const;
    // 校验 magic/版本/长度一致性；失败返回 false（调用方走全量重建）
    bool load(const QString &filePath, QChar *drive, quint64 *volumeSerial,
              quint64 *journalId, quint64 *usn, QString *error = nullptr);

private:
    void appendName(FileIndexEntry &e, const QString &name, const QString &low);

    QVector<FileIndexEntry> m_entries;
    QHash<quint64, int> m_byFrn;    // FRN → m_entries 下标
    QVector<char16_t> m_origPool;   // 原样文件名背靠背（无分隔）
    QVector<char16_t> m_lowerPool;  // 小写文件名背靠背（匹配池）
};

} // namespace goodybox

Q_DECLARE_METATYPE(goodybox::FileSearchResult)
