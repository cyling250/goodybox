#include "FileIndex.h"

#include <QDataStream>
#include <QFile>
#include <QSaveFile>
#include <QVarLengthArray>

#include <cstring>

namespace goodybox {

// 名字小写折叠：ASCII 快路径即可匹配用（fastfind 同策略），含非 ASCII 时
// 整名 QString::toLower。建索引（upsert）与查询解析（parseSearchQuery）
// 共用本函数——两侧口径绝不漂移
QString foldLowerName(const QString &name)
{
    bool ascii = true;
    for (const QChar ch : name)
        if (ch.unicode() >= 0x80) {
            ascii = false;
            break;
        }
    if (!ascii)
        return name.toLower();
    QString out = name;
    for (QChar &ch : out)
        if (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z'))
            ch = QChar(ch.unicode() + 32);
    return out;
}

void FileIndex::appendName(FileIndexEntry &e, const QString &name, const QString &low)
{
    e.nameLen = quint32(name.size());
    e.nameOff = quint32(m_origPool.size());
    m_origPool.resize(m_origPool.size() + name.size());
    if (e.nameLen)
        memcpy(m_origPool.data() + e.nameOff, name.constData(),
               size_t(e.nameLen) * sizeof(char16_t));
    e.lowLen = quint32(low.size());
    e.lowOff = quint32(m_lowerPool.size());
    m_lowerPool.resize(m_lowerPool.size() + low.size());
    if (e.lowLen)
        memcpy(m_lowerPool.data() + e.lowOff, low.constData(),
               size_t(e.lowLen) * sizeof(char16_t));
}

void FileIndex::upsert(quint64 frn, quint64 parentFrn, const QString &name,
                       quint32 attrs, quint64 size)
{
    // 卷根记录（parent==self，MFT 5 号）名字不入池：路径由卷前缀派生，
    // 根自身不贡献路径段
    const QString nm = (parentFrn == frn) ? QString() : name;
    const int existing = m_byFrn.value(frn, -1);
    if (existing >= 0) {
        FileIndexEntry &e = m_entries[existing];
        const QString low = foldLowerName(nm);
        if (e.nameLen == quint32(nm.size()) && e.lowLen == quint32(low.size())) {
            // 长度不变：原位覆盖池槽位（改名/重建是增量高频路径，免泄漏）
            if (e.nameLen)
                memcpy(m_origPool.data() + e.nameOff, nm.constData(),
                       size_t(e.nameLen) * sizeof(char16_t));
            if (e.lowLen)
                memcpy(m_lowerPool.data() + e.lowOff, low.constData(),
                       size_t(e.lowLen) * sizeof(char16_t));
        } else {
            // 长度变化（非 ASCII 折叠变长等，罕见）：追加新槽，旧槽待全量重建回收
            appendName(e, nm, low);
        }
        e.parentFrn = parentFrn;
        e.attrs = attrs;
        if (size) // USN 增量不带尺寸，不冲掉 $MFT 直读建立的已知尺寸
            e.size = size;
        return;
    }
    FileIndexEntry e;
    e.frn = frn;
    e.parentFrn = parentFrn;
    e.attrs = attrs;
    e.size = size;
    appendName(e, nm, foldLowerName(nm));
    m_byFrn.insert(frn, int(m_entries.size()));
    m_entries.append(e);
}

// swap-with-last 摘除（下标不稳定，外部一律以 FRN 定位——头文件注释）
void FileIndex::removeByFrn(quint64 frn)
{
    const auto it = m_byFrn.constFind(frn);
    if (it == m_byFrn.cend())
        return;
    const int idx = it.value();
    m_byFrn.erase(it);
    const int last = int(m_entries.size()) - 1;
    if (idx != last) {
        m_entries[idx] = m_entries[last];
        m_byFrn.insert(m_entries.at(idx).frn, idx);
    }
    m_entries.removeLast();
}

void FileIndex::clear()
{
    m_entries.clear();
    m_byFrn.clear();
    m_origPool.clear();
    m_lowerPool.clear();
}

QString FileIndex::pathFor(int entryIdx, const QString &rootPrefix,
                           QHash<quint64, QString> *pathCache) const
{
    // 自底向上收集父链，遇「缓存命中 / 卷根 / 断链」即止；再自顶向下拼接并
    // 回填缓存。父链高度共享（兄弟条目同父），缓存把单卷查询的路径重建从
    // O(深度×命中) 降到 O(1) 均摊
    QVarLengthArray<int, 64> chain;
    QString base = QStringLiteral("(?)"); // 循环异常退出（链损坏）时的显式标记
    int cur = entryIdx;
    for (int depth = 0; depth < 128; ++depth) {
        const FileIndexEntry &e = m_entries.at(cur);
        if (pathCache) {
            const auto it = pathCache->constFind(e.frn);
            if (it != pathCache->cend()) {
                base = it.value();
                break;
            }
        }
        chain.append(cur);
        if (e.parentFrn == e.frn) { // 卷根（parent==self）
            base = QString();
            break;
        }
        const int p = m_byFrn.value(e.parentFrn, -1);
        if (p < 0) { // 父项瞬缺（删除批次未追平的瞬态），显式占位不中断
            base = QStringLiteral("(?)");
            break;
        }
        cur = p;
    }
    QString rel = base;
    for (int i = chain.size() - 1; i >= 0; --i) {
        const FileIndexEntry &e = m_entries.at(chain[i]);
        if (e.nameLen > 0) {
            if (!rel.isEmpty())
                rel += QLatin1Char('/');
            rel += QString::fromRawData(
                reinterpret_cast<const QChar *>(m_origPool.constData() + e.nameOff),
                qsizetype(e.nameLen));
        }
        if (pathCache)
            pathCache->insert(e.frn, rel);
    }
    return rootPrefix + rel;
}

// ---- 快照持久化（原子写 QSaveFile；布局见 FileIndex.h 注释）----
// 头 60 字节：magic(8) + 版本(4) + 盘符(4) + serial(8) + journalId(8) +
// usn 游标(8) + 条目数(4) + 原样名字符数(8) + 小写名字符数(8)

bool FileIndex::save(const QString &filePath, QChar drive, quint64 volumeSerial,
                     quint64 journalId, quint64 usn, QString *error) const
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    static const char kMagic[8] = {'G', 'B', 'F', 'S', 'I', 'D', 'X', '1'};
    file.write(kMagic, sizeof(kMagic));
    QDataStream ds(&file);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << quint32(1); // 快照格式版本
    ds << quint8(quint8(drive.toLatin1())) << quint8(0) << quint16(0);
    ds << volumeSerial << journalId << usn;
    ds << quint32(m_entries.size());
    ds << quint64(m_origPool.size()) << quint64(m_lowerPool.size());
    // 条目/名字池裸拷贝（布局由 static_assert 钉死；x86/Windows 小端前提）
    if (!m_entries.isEmpty())
        ds.writeRawData(reinterpret_cast<const char *>(m_entries.constData()),
                        int(m_entries.size() * sizeof(FileIndexEntry)));
    if (!m_origPool.isEmpty())
        ds.writeRawData(reinterpret_cast<const char *>(m_origPool.constData()),
                        int(m_origPool.size() * 2));
    if (!m_lowerPool.isEmpty())
        ds.writeRawData(reinterpret_cast<const char *>(m_lowerPool.constData()),
                        int(m_lowerPool.size() * 2));
    if (!file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

bool FileIndex::load(const QString &filePath, QChar *drive, quint64 *volumeSerial,
                     quint64 *journalId, quint64 *usn, QString *error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    char magic[8];
    if (file.read(magic, sizeof(magic)) != sizeof(magic)
        || memcmp(magic, "GBFSIDX1", sizeof(magic)) != 0) {
        if (error)
            *error = QStringLiteral("快照头不识别");
        return false;
    }
    QDataStream ds(&file);
    ds.setByteOrder(QDataStream::LittleEndian);
    quint32 version = 0;
    quint8 dl = 0, r1 = 0;
    quint16 r2 = 0;
    quint64 serial = 0, jid = 0, us = 0, origChars = 0, lowChars = 0;
    quint32 entryCount = 0;
    ds >> version >> dl >> r1 >> r2 >> serial >> jid >> us >> entryCount;
    ds >> origChars >> lowChars;
    // 版本 + 上限防御（损坏文件不得撑爆内存）+ 全长一致性三重校验
    constexpr quint64 kMaxEntries = 100'000'000;
    constexpr quint64 kMaxChars = 1'000'000'000;
    const qint64 expected = qint64(60) + qint64(entryCount) * qint64(sizeof(FileIndexEntry))
                            + (qint64(origChars) + qint64(lowChars)) * 2;
    if (version != 1 || entryCount > kMaxEntries || origChars > kMaxChars
        || lowChars > kMaxChars || expected != file.size()) {
        if (error)
            *error = QStringLiteral("快照校验失败（版本/尺寸不符）");
        return false;
    }
    m_entries.resize(qsizetype(entryCount));
    if (entryCount) {
        const int want = int(entryCount) * int(sizeof(FileIndexEntry));
        if (ds.readRawData(reinterpret_cast<char *>(m_entries.data()), want) != want) {
            if (error)
                *error = QStringLiteral("快照条目读取不完整");
            return false;
        }
    }
    m_origPool.resize(qsizetype(origChars));
    m_lowerPool.resize(qsizetype(lowChars));
    if (origChars) {
        const int want = int(origChars) * 2;
        if (ds.readRawData(reinterpret_cast<char *>(m_origPool.data()), want) != want) {
            if (error)
                *error = QStringLiteral("快照名字池读取不完整");
            return false;
        }
    }
    if (lowChars) {
        const int want = int(lowChars) * 2;
        if (ds.readRawData(reinterpret_cast<char *>(m_lowerPool.data()), want) != want) {
            if (error)
                *error = QStringLiteral("快照折叠池读取不完整");
            return false;
        }
    }
    m_byFrn.clear();
    m_byFrn.reserve(int(entryCount) * 2);
    for (int i = 0; i < m_entries.size(); ++i)
        m_byFrn.insert(m_entries.at(i).frn, i);
    if (drive)
        *drive = QChar::fromLatin1(char(dl));
    if (volumeSerial)
        *volumeSerial = serial;
    if (journalId)
        *journalId = jid;
    if (usn)
        *usn = us;
    return true;
}

} // namespace goodybox
