#include "UsnJournal.h"

#include <QDateTime>

#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>

namespace poptools {

namespace {

// ---- Win32 结构与常量（fastfind 的 pack(1) 自带定义：绕开 SDK 版本差异，
//      双布局判别不依赖编译期结构体布局） ----
#pragma pack(push, 1)

struct ReadUsnJournalDataV0
{
    quint64 StartUsn;
    quint32 ReasonMask;
    quint32 ReturnOnlyOnClose;
    quint64 Timeout;
    quint64 BytesToWaitFor;
    quint64 UsnJournalID;
};

struct UsnJournalDataV0
{
    quint64 UsnJournalID;
    quint64 FirstUsn;
    quint64 NextUsn;
    quint64 LowestValidUsn;
    quint64 MaxUsn;
    quint64 MaximumSize;
    quint64 AllocationDelta;
};

// FSCTL_ENUM_USN_DATA 输入（V0）：注意首字段是 MFT 文件引用号而非 USN，
// 每轮调用回填输出缓冲头 8 字节，直到 ERROR_HANDLE_EOF
struct MftEnumDataV0
{
    quint64 StartFileReferenceNumber;
    quint32 LowUsn;
    quint32 HighUsn;
};

struct NtfsFileRecordHeader
{
    quint32 signature;            // 'FILE'
    quint16 usaOffset;
    quint16 usaCount;
    quint64 usn;
    quint16 sequenceNumber;
    quint16 referenceCount;
    quint16 firstAttributeOffset;
    quint16 flags;                // bit0 = in use
    quint32 bytesInUse;
    quint32 bytesAllocated;
};

struct NtfsAttributeHeader
{
    quint32 type;                 // 0x30 = $FILE_NAME
    quint32 length;
    quint8 nonResident;
    quint8 nameLength;
    quint16 nameOffset;
    quint16 flagsAttr;
    quint16 attributeId;
    // 常驻值描述在 +0x10：valueLength(u32)、valueOffset(u16)
};

struct NtfsFileNameAttribute
{
    quint64 parentFrn;
    quint64 creationTime, modificationTime, mftModificationTime, readTime;
    quint64 allocatedSize, realSize;
    quint32 flagsFn;              // 0x10000000 = 目录
    quint32 reparse;
    quint8 nameLength;            // 字符数
    quint8 namespaceId;           // 0 POSIX / 1 Win32 / 2 DOS / 3 Win32+DOS
    // WCHAR name[] 紧随其后
};

#pragma pack(pop)

constexpr quint64 kRootFrn = 5;                       // NTFS 根目录 MFT 记录号
constexpr quint64 kFrnMask = 0xFFFFFFFFFFFFULL;       // 低 48 位 = 记录号（去序号）
constexpr DWORD kReasonFileCreate = 0x00000100;
constexpr DWORD kReasonFileDelete = 0x00000200;
constexpr DWORD kReasonRenameOldName = 0x00001000;
constexpr DWORD kReasonRenameNewName = 0x00002000;
// narrow 掩码（WinShun 口径）：只要建/删/改名四类，DATA_*/CLOSE 等噪声不进引擎
constexpr DWORD kReasonMask =
    kReasonFileCreate | kReasonFileDelete | kReasonRenameOldName | kReasonRenameNewName;

bool readAligned(HANDLE h, quint64 byteOffset, void *dst, quint32 bytes)
{
    LARGE_INTEGER pos;
    pos.QuadPart = LONGLONG(byteOffset);
    if (!SetFilePointerEx(h, pos, nullptr, FILE_BEGIN))
        return false;
    DWORD got = 0;
    while (bytes > 0) {
        if (!ReadFile(h, dst, bytes, &got, nullptr) || got == 0)
            return false;
        dst = static_cast<char *>(dst) + got;
        bytes -= got;
    }
    return true;
}

struct DataRun
{
    quint64 lcn;
    quint64 clusters;
};

// Update Sequence Array fixup：把每扇区尾两字节的校验值换回真实数据（原地）
bool applyUsaFixups(quint8 *rec, quint32 recLen)
{
    NtfsFileRecordHeader *hdr = reinterpret_cast<NtfsFileRecordHeader *>(rec);
    if (hdr->signature != 0x454C4946) // 'FILE'
        return false;
    const quint16 usaOff = hdr->usaOffset, usaCnt = hdr->usaCount;
    if (usaOff < 48 || usaCnt == 0
        || quint32(usaOff) + quint32(usaCnt) * 2u > recLen)
        return false;
    const quint16 *usa = reinterpret_cast<const quint16 *>(rec + usaOff);
    constexpr quint32 kSectorSize = 512; // NTFS 硬性规定
    if (quint32(usaCnt - 1) != recLen / kSectorSize)
        return false;
    for (quint32 s = 0; s + 1 < usaCnt; ++s) {
        quint16 *tail = reinterpret_cast<quint16 *>(rec + (s + 1) * kSectorSize - 2);
        if (*tail != usa[0]) // 扇区陈旧/损坏
            return false;
        *tail = usa[s + 1];
    }
    return true;
}

// 非常驻 $DATA 的 runlist 解析（压缩/稀疏 $MFT 的关键；实测真卷常碎成多 run）
bool parseDataRuns(const quint8 *attr, quint32 attrLen, std::vector<DataRun> &runs)
{
    quint16 runListOffset = 0;
    memcpy(&runListOffset, attr + 0x20, 2);
    if (runListOffset == 0 || runListOffset >= attrLen)
        return false;
    const quint8 *p = attr + runListOffset;
    const quint8 *end = attr + attrLen;
    quint64 prevLcn = 0;
    while (p < end && *p) {
        const quint8 hdrB = *p++;
        const int offBytes = hdrB >> 4, lenBytes = hdrB & 0xF;
        if (lenBytes == 0 || lenBytes > 8 || offBytes > 8)
            return false;
        if (p + lenBytes + offBytes > end)
            return false;
        quint64 clusters = 0;
        memcpy(&clusters, p, lenBytes);
        p += lenBytes;
        qint64 delta = 0;
        memcpy(&delta, p, offBytes);
        p += offBytes;
        if (offBytes < 8 && (p[-1] & 0x80)) // 有符号补码扩展
            delta -= qint64(1) << (offBytes * 8);
        prevLcn = delta >= 0 ? prevLcn + quint64(delta)
                             : quint64(qint64(prevLcn) + delta);
        runs.push_back({prevLcn, clusters});
    }
    return !runs.empty();
}

struct Harvested
{
    quint64 parent = 0;
    bool isDir = false;
    quint64 realSize = 0;
    const wchar_t *name = nullptr;
    int nameLen = 0;
};

// 从一条 fixup 完毕的 FILE 记录提取 $FILE_NAME（父 FRN + 首个非 DOS 名）。
// 硬链接的多名字只取首个（路径重建走父链，别名条目对搜索价值有限）
bool harvestRecordNames(const quint8 *rec, quint32 recLen, Harvested &out)
{
    const NtfsFileRecordHeader *hdr = reinterpret_cast<const NtfsFileRecordHeader *>(rec);
    if (!(hdr->flags & 0x0001)) // 空闲/已删槽位
        return false;
    out = Harvested{};
    quint32 off = hdr->firstAttributeOffset;
    for (int guard = 0; guard < 64; ++guard) {
        if (off + 0x18 > recLen)
            break;
        const NtfsAttributeHeader *at =
            reinterpret_cast<const NtfsAttributeHeader *>(rec + off);
        if (at->type == 0xFFFFFFFF) // 属性终止符
            break;
        if (at->length < 0x18 || off + at->length > recLen)
            break;
        if (at->type == 0x30 && !at->nonResident && at->nameLength == 0) {
            quint32 valueLen = 0;
            quint16 valueOff = 0;
            memcpy(&valueLen, rec + off + 0x10, 4);
            memcpy(&valueOff, rec + off + 0x14, 2);
            const quint32 attrEnd = off + at->length;
            if (valueOff >= 0x18
                && off + valueOff + sizeof(NtfsFileNameAttribute) <= attrEnd) {
                const NtfsFileNameAttribute *fn =
                    reinterpret_cast<const NtfsFileNameAttribute *>(rec + off + valueOff);
                if (fn->namespaceId == 2) { // 纯 DOS 8.3 别名：跳过
                    off += at->length;
                    continue;
                }
                const wchar_t *name =
                    reinterpret_cast<const wchar_t *>(fn + 1);
                const int nlen = int(fn->nameLength);
                if (nlen > 0
                    && reinterpret_cast<const quint8 *>(name) + nlen * 2
                           <= rec + attrEnd) {
                    out.parent = fn->parentFrn & kFrnMask;
                    out.isDir = (fn->flagsFn & 0x10000000) != 0;
                    out.realSize = fn->realSize;
                    out.name = name;
                    out.nameLen = nlen;
                    return true; // 首个非 DOS 名即用
                }
            }
        }
        off += at->length;
    }
    return false;
}

// ---- USN 记录双布局解析（fastfind parseRecord 原样移植）----
// 实测两种布局并存：经典 V2（FRN@12/parent@20/reason@44/attrs@56/names@60/62）
// 与 Win11 "V4 形"（FRN@8/parent@16/reason@40/attrs@52/names@56，nameOff 恒 60）
struct ParsedRecord
{
    quint64 frn = 0, parent = 0;
    quint32 reason = 0, attrs = 0;
    const wchar_t *name = nullptr;
    int nameLen = 0;
};

bool parseRecord(const quint8 *p, const quint8 *end, ParsedRecord &out)
{
    if (p + 60 > end)
        return false;
    const quint32 rl = *reinterpret_cast<const quint32 *>(p);
    if (rl < 60 || p + rl > end)
        return false;
    quint16 noff = *reinterpret_cast<const quint16 *>(p + 58);
    if (noff == 60) { // V4 形
        out.frn = *reinterpret_cast<const quint64 *>(p + 8) & kFrnMask;
        out.parent = *reinterpret_cast<const quint64 *>(p + 16) & kFrnMask;
        out.reason = *reinterpret_cast<const quint32 *>(p + 40);
        out.attrs = *reinterpret_cast<const quint32 *>(p + 52);
        out.nameLen = int(*reinterpret_cast<const quint16 *>(p + 56)) / 2;
    } else { // 经典 V2
        out.frn = *reinterpret_cast<const quint64 *>(p + 12) & kFrnMask;
        out.parent = *reinterpret_cast<const quint64 *>(p + 20) & kFrnMask;
        out.reason = *reinterpret_cast<const quint32 *>(p + 44);
        out.attrs = *reinterpret_cast<const quint32 *>(p + 56);
        out.nameLen = int(*reinterpret_cast<const quint16 *>(p + 60)) / 2;
        noff = *reinterpret_cast<const quint16 *>(p + 62);
    }
    out.name = reinterpret_cast<const wchar_t *>(p + noff);
    return out.nameLen > 0 && noff + out.nameLen * 2 <= rl;
}

// 增量语义（对 fastfind 的刻意偏差）：DELETE → 摘除；CREATE/NEW_NAME → 覆盖
// 插入；OLD_NAME 不动，等 NEW_NAME 覆盖——跨批次分裂（改名对被 256KB 缓冲
// 切开）时旧名短暂残留仍可搜到，好过 fastfind 的「先摘除再等新名」整条丢失
void applyRecord(FileIndex &index, const ParsedRecord &r)
{
    if (r.reason & kReasonFileDelete) {
        index.removeByFrn(r.frn);
        return;
    }
    if (r.reason & (kReasonFileCreate | kReasonRenameNewName)) {
        index.upsert(r.frn, r.parent, QString::fromWCharArray(r.name, r.nameLen),
                     r.attrs);
    }
}

} // namespace

void *const UsnJournal::kInvalidHandle = INVALID_HANDLE_VALUE;

bool UsnJournal::open(QChar drive)
{
    close();
    const QString path = QStringLiteral("\\\\.\\%1:").arg(drive);
    HANDLE h = CreateFileW(reinterpret_cast<const wchar_t *>(path.utf16()), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    m_handle = h;
    m_drive = drive;
    // 卷序列号（快照签名）；文件系统名顺带复检
    const wchar_t root[8] = {wchar_t(drive.unicode()), L':', L'\\', 0};
    DWORD serial = 0;
    wchar_t fsName[64] = {};
    if (GetVolumeInformationW(root, nullptr, 0, &serial, nullptr, nullptr, fsName, 64)
        && lstrcmpiW(fsName, L"NTFS") == 0)
        m_volumeSerial = serial;
    if (!queryJournalInfo()) {
        close();
        return false;
    }
    return true;
}

void UsnJournal::close()
{
    if (m_handle != kInvalidHandle) {
        CloseHandle(HANDLE(m_handle));
        m_handle = kInvalidHandle;
    }
    m_drive = QChar();
    m_volumeSerial = 0;
    m_journalId = 0;
    m_lowestValidUsn = 0;
    m_nextUsn = 0;
    m_maxUsn = 0;
}

bool UsnJournal::queryJournalInfo()
{
    UsnJournalDataV0 jd{};
    DWORD br = 0;
    if (!DeviceIoControl(HANDLE(m_handle), FSCTL_QUERY_USN_JOURNAL, nullptr, 0, &jd,
                         sizeof(jd), &br, nullptr))
        return false;
    m_journalId = jd.UsnJournalID;
    m_lowestValidUsn = jd.LowestValidUsn;
    m_nextUsn = jd.NextUsn;
    m_maxUsn = jd.MaxUsn;
    return true;
}

bool UsnJournal::enumerateAll(FileIndex &index, const std::function<void(int)> &progress)
{
    index.clear();
    quint64 count = 0;
    if (enumerateMftDirect(index, progress, count))
        return true;
    // $MFT 直读失败（权限/几何异常）→ FSCTL 枚举降级（新版 Windows 有漏
    // 记录风险，enumerateAllUsnEnum 顶部注释；漏掉的部分靠 USN 增量自愈）
    index.clear();
    return enumerateAllUsnEnum(index, progress);
}

// ---- $MFT 直读（fastfind readVolumeMftDirect 移植）----

bool UsnJournal::enumerateMftDirect(FileIndex &index,
                                    const std::function<void(int)> &progress,
                                    quint64 &count)
{
    count = 0;
    HANDLE h = HANDLE(m_handle);
    // 1. boot 扇区几何
    quint8 bs[512];
    if (!readAligned(h, 0, bs, sizeof(bs)))
        return false;
    if (memcmp(bs + 3, "NTFS", 4) != 0)
        return false;
    quint16 bytesPerSector = 0;
    memcpy(&bytesPerSector, bs + 0x0B, 2);
    const quint8 sectorsPerCluster = bs[0x0D];
    quint64 mftLcn = 0;
    memcpy(&mftLcn, bs + 0x30, 8);
    const qint8 clustersPerRecord = qint8(bs[0x40]); // 负值 => 2^(-v) 字节
    const quint32 clusterSize = quint32(bytesPerSector) * sectorsPerCluster;
    const quint32 recLen = clustersPerRecord < 0
                               ? (1u << (-clustersPerRecord))
                               : quint32(clustersPerRecord) * clusterSize;
    if (bytesPerSector != 512 || recLen < 256 || recLen > 8192 || clusterSize == 0)
        return false;

    // 2. $MFT 自身（record 0）的 $DATA runlist
    std::vector<quint8> rec0(recLen);
    if (!readAligned(h, mftLcn * clusterSize, rec0.data(), recLen))
        return false;
    if (!applyUsaFixups(rec0.data(), recLen))
        return false;
    std::vector<DataRun> runs;
    {
        const NtfsFileRecordHeader *hdr =
            reinterpret_cast<const NtfsFileRecordHeader *>(rec0.data());
        quint32 off = hdr->firstAttributeOffset;
        for (int guard = 0; guard < 64; ++guard) {
            if (off + 0x18 > recLen)
                break;
            const NtfsAttributeHeader *at =
                reinterpret_cast<const NtfsAttributeHeader *>(rec0.data() + off);
            if (at->type == 0xFFFFFFFF)
                break;
            if (at->length < 0x18 || off + at->length > recLen)
                break;
            if (at->type == 0x80 && at->nonResident) {
                if (!parseDataRuns(rec0.data() + off, at->length, runs))
                    return false;
                break;
            }
            off += at->length;
        }
    }
    if (runs.empty())
        return false;

    // 3. 逐 run 分块裸读 + 逐记录 fixup/解析；记录号即 FRN
    constexpr quint32 kChunkBytes = 8u << 20; // 8 MiB
    std::vector<quint8> chunk(kChunkBytes);
    Harvested hv;
    quint64 recordNumber = 0;
    qint64 lastProgress = 0;
    for (const DataRun &run : runs) {
        const quint64 runBytes = run.clusters * clusterSize;
        for (quint64 done = 0; done < runBytes;) {
            quint32 want = quint32(qMin<quint64>(kChunkBytes, runBytes - done));
            want -= want % recLen; // 保持记录边界
            if (want == 0)
                break;
            if (!readAligned(h, run.lcn * clusterSize + done, chunk.data(), want))
                break;
            for (quint64 o = 0; o + recLen <= want; o += recLen) {
                quint8 *rec = chunk.data() + o;
                if (!applyUsaFixups(rec, recLen))
                    continue;
                if (!harvestRecordNames(rec, recLen, hv))
                    continue;
                index.upsert(recordNumber + o / recLen, hv.parent,
                             QString::fromWCharArray(hv.name, hv.nameLen),
                             hv.isDir ? FileIndexEntry::kAttrDirectory : 0u,
                             hv.realSize);
            }
            recordNumber += want / recLen;
            done += want;
            if (progress) {
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                if (now - lastProgress >= 200) { // 引擎侧状态行节流口径
                    lastProgress = now;
                    progress(int(recordNumber));
                }
            }
        }
    }
    count = recordNumber;
    return index.count() > 0;
}

// ---- FSCTL_ENUM_USN_DATA 降级（V0 经典循环，usnquery/fastfind 同款）----

bool UsnJournal::enumerateAllUsnEnum(FileIndex &index,
                                     const std::function<void(int)> &progress)
{
    std::vector<quint8> buf(size_t(1) << 20); // 1 MiB
    MftEnumDataV0 med{};
    med.StartFileReferenceNumber = 0;
    med.LowUsn = 0;
    med.HighUsn = DWORD(qMin<quint64>(m_maxUsn, 0xFFFFFFFFULL)); // V0 该域 32 位
    quint64 count = 0;
    qint64 lastProgress = 0;
    for (;;) {
        DWORD bytes = 0;
        if (!DeviceIoControl(HANDLE(m_handle), FSCTL_ENUM_USN_DATA, &med, sizeof(med),
                             buf.data(), DWORD(buf.size()), &bytes, nullptr))
            return GetLastError() == ERROR_HANDLE_EOF; // EOF = 正常收尾
        if (bytes <= sizeof(quint64))
            return true;
        med.StartFileReferenceNumber = *reinterpret_cast<quint64 *>(buf.data());
        const quint8 *p = buf.data() + sizeof(quint64);
        const quint8 *end = buf.data() + bytes;
        while (p + 8 <= end) {
            const DWORD rl = *reinterpret_cast<const DWORD *>(p);
            if (rl == 0 || p + rl > end)
                break;
            ParsedRecord r;
            if (parseRecord(p, p + rl, r)) {
                index.upsert(r.frn, r.parent, QString::fromWCharArray(r.name, r.nameLen),
                             r.attrs);
                ++count;
            }
            p += rl;
        }
        if (progress) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (now - lastProgress >= 200) {
                lastProgress = now;
                progress(int(count));
            }
        }
    }
}

// ---- 实时增量（FSCTL_READ_USN_JOURNAL 轮询）----

bool UsnJournal::applyDelta(FileIndex &index, quint64 &sinceUsn, bool *needRescan,
                            bool *mutated)
{
    if (needRescan)
        *needRescan = false;
    if (mutated)
        *mutated = false;
    if (!isOpen()) {
        if (needRescan)
            *needRescan = true;
        return false;
    }
    // 每轮刷新日志信息：journalId 换代 / 游标低于最低有效位（卷绕/清空）→ 重建
    if (!queryJournalInfo() || sinceUsn < m_lowestValidUsn) {
        if (needRescan)
            *needRescan = true;
        return false;
    }
    std::vector<quint8> buf(size_t(1) << 18); // 256 KiB，足够 400ms 轮询窗口
    bool any = false;
    for (;;) {
        // ReturnOnlyOnClose 必须为 FALSE（WinShun 实测口径）：置 TRUE 时改名
        // 记录在关簿前只带旧名，引擎会漏掉新名
        ReadUsnJournalDataV0 rq{sinceUsn, kReasonMask, 0, 0, 0, m_journalId};
        DWORD br = 0;
        if (!DeviceIoControl(HANDLE(m_handle), FSCTL_READ_USN_JOURNAL, &rq, sizeof(rq),
                             buf.data(), DWORD(buf.size()), &br, nullptr)) {
            // 游标过期/日志被禁用清空 → 全量重建（fastfind 同款自愈路径）
            if (needRescan)
                *needRescan = true;
            return false;
        }
        if (br <= sizeof(quint64))
            break;
        sinceUsn = *reinterpret_cast<quint64 *>(buf.data());
        const quint8 *p = buf.data() + sizeof(quint64);
        const quint8 *end = buf.data() + br;
        while (p + 8 <= end) {
            const DWORD rl = *reinterpret_cast<const DWORD *>(p);
            if (rl == 0 || p + rl > end)
                break;
            ParsedRecord r;
            if (parseRecord(p, end, r)) {
                applyRecord(index, r);
                any = true;
            }
            p += rl;
        }
    }
    if (mutated)
        *mutated = any;
    return true;
}

// ---- 目录游走兜底（兼容模式；注释见头文件）----

bool UsnJournal::enumerateByWalk(QChar drive, FileIndex &index,
                                 const std::function<void(int)> &progress)
{
    index.clear();
    // \\?\ 前缀：绕开 MAX_PATH（游走深度不可控）；目录路径一律反斜杠
    const QString root = QStringLiteral("\\\\?\\%1:\\" ).arg(drive);
    quint64 rootFrn = kRootFrn;
    // 根目录 FRN（NTFS 恒为 5，仍实测取一次防特例）
    HANDLE hRoot = CreateFileW(reinterpret_cast<const wchar_t *>(root.utf16()),
                               GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                               nullptr);
    if (hRoot != INVALID_HANDLE_VALUE) {
        FILE_ID_INFO info{};
        if (GetFileInformationByHandleEx(hRoot, FileIdInfo, &info, sizeof(info)))
            rootFrn = *reinterpret_cast<const quint64 *>(info.FileId.Identifier);
        CloseHandle(hRoot);
    }
    index.upsert(rootFrn, rootFrn, QString(), FileIndexEntry::kAttrDirectory);

    struct WalkDir
    {
        QString ntPath; // \\?\C:\dir\ 形态（含尾反斜杠）
        quint64 frn;    // 该目录自身 FRN（枚举其子项时的父指针）
    };
    std::vector<WalkDir> queue;
    queue.reserve(1024);
    queue.push_back({root, rootFrn});
    qint64 count = 0;
    qint64 lastProgress = 0;
    for (size_t i = 0; i < queue.size(); ++i) {
        const WalkDir dir = queue[i];
        HANDLE h = CreateFileW(reinterpret_cast<const wchar_t *>(dir.ntPath.utf16()),
                               GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                               nullptr);
        if (h == INVALID_HANDLE_VALUE)
            continue; // 拒访目录（系统保护项等）静默跳过
        std::vector<quint8> buf(size_t(1) << 16, 0); // 零初始化：NextEntryOffset==0
                                                     // 为 OS 写入链的终止符
        bool first = true;
        for (;;) {
            // 首调 Restart 类从头枚举；后续常规类续读；FALSE = 无更多条目收尾
            //（该函数无字节数出参，链终止符在数据内）
            const FILE_INFO_BY_HANDLE_CLASS cls = first ? FileIdBothDirectoryRestartInfo
                                                        : FileIdBothDirectoryInfo;
            if (!GetFileInformationByHandleEx(h, cls, buf.data(), DWORD(buf.size())))
                break;
            first = false;
            auto *info = reinterpret_cast<FILE_ID_BOTH_DIR_INFO *>(buf.data());
            const quint8 *end = buf.data() + buf.size();
            for (;;) {
                const quint8 *namePtr = reinterpret_cast<const quint8 *>(info->FileName);
                if (namePtr + info->FileNameLength <= end && info->FileNameLength > 0) {
                    const QStringView name(
                        reinterpret_cast<const char16_t *>(info->FileName),
                        int(info->FileNameLength) / 2);
                    if (name != u"." && name != u"..") {
                        const bool isDir =
                            (info->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                        index.upsert(quint64(info->FileId.QuadPart), dir.frn,
                                     QString::fromWCharArray(info->FileName,
                                                             int(info->FileNameLength) / 2),
                                     info->FileAttributes);
                        ++count;
                        // reparse 目录不下钻（符号链接/junction 防循环；条目本身保留）
                        if (isDir && (info->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0)
                            queue.push_back({dir.ntPath + QString(name)
                                                 + QLatin1Char('\\'),
                                             quint64(info->FileId.QuadPart)});
                    }
                }
                if (info->NextEntryOffset == 0
                    || reinterpret_cast<quint8 *>(info) + info->NextEntryOffset > end)
                    break;
                info = reinterpret_cast<FILE_ID_BOTH_DIR_INFO *>(
                    reinterpret_cast<quint8 *>(info) + info->NextEntryOffset);
            }
            if (progress) {
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                if (now - lastProgress >= 200) {
                    lastProgress = now;
                    progress(int(count));
                }
            }
        }
        CloseHandle(h);
    }
    return index.count() > 1; // 根之外至少有一条 = 卷可读
}

bool UsnJournal::isIndexableVolume(QChar drive, quint64 *volumeSerial)
{
    const wchar_t root[8] = {wchar_t(drive.unicode()), L':', L'\\', 0};
    if (GetDriveTypeW(root) != DRIVE_FIXED) // v1 口径：固定盘（需求单代决）
        return false;
    wchar_t fs[64] = {};
    DWORD serial = 0;
    if (!GetVolumeInformationW(root, nullptr, 0, &serial, nullptr, nullptr, fs, 64))
        return false;
    if (lstrcmpiW(fs, L"NTFS") != 0)
        return false;
    if (volumeSerial)
        *volumeSerial = serial;
    return true;
}

} // namespace poptools
