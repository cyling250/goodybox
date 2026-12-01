#pragma once

#include <QChar>
#include <QString>
#include <functional>

#include <vector>

#include "FileIndex.h"

namespace goodybox {

// ============================================================
// UsnJournal：单 NTFS 卷的索引源与实时增量监听（T-093）。
//
// 全量构建优先 $MFT 直读（boot 扇区几何 → $MFT record 0 的 $DATA runlist →
// 分块裸读 + USA fixup → $FILE_NAME 解析）。不走 FSCTL_ENUM_USN_DATA 主路径：
// fastfind（MIT）在 Win11 26100 实测该调用静默漏记录（160 万文件漏 5.6 万，
// 含 C:\Windows 本身；本机 26300 同代），Everything 1.5/fastfind/WinShun 三个
// 成熟实现均改走直读；本类仅把 FSCTL 枚举留作直读失败的降级。
// 增量走 FSCTL_READ_USN_JOURNAL 轮询；记录解析兼容两种实测布局
//（经典 V2 / Win11 V4 形，以 FileNameOffset==60 判别）。
//
// 移植来源（均 MIT，浅克隆于 F:\_refs\usn-search-study\，GoodyBox 仓库外）：
//   * fjgoo/fastfind —— readVolumeMftDirect/parseRecord/pumpWatch 全流程；
//   * LingCore/WinShun —— 增量会话语义（ReturnOnlyOnClose 必须为 FALSE，
//     否则改名记录拿不到旧名；narrow ReasonMask 降噪）。
// FRN 一律取低 48 位（= MFT 记录号），与 $MFT 直读的记录号口径对齐。
// ============================================================
class UsnJournal
{
public:
    UsnJournal() = default;
    ~UsnJournal() { close(); }
    UsnJournal(const UsnJournal &) = delete;
    UsnJournal &operator=(const UsnJournal &) = delete;

    // 打开 \\.\C: 读句柄（FILE_FLAG_NO_BUFFERING）并查 USN 日志信息。
    // 失败（权限/非 NTFS/无日志）返回 false，调用方按「不可索引」处理
    bool open(QChar drive);
    void close();
    bool isOpen() const { return m_handle != kInvalidHandle; }

    quint64 journalId() const { return m_journalId; }
    quint64 lowestValidUsn() const { return m_lowestValidUsn; }
    quint64 nextUsn() const { return m_nextUsn; }
    quint64 volumeSerial() const { return m_volumeSerial; }
    QChar drive() const { return m_drive; }

    // 全量构建：$MFT 直读，失败降级 FSCTL_ENUM_USN_DATA（V0 经典循环）。
    // progress 按已扫记录数打点（引擎侧节流发状态行）。返回 false = 卷不可索引
    bool enumerateAll(FileIndex &index, const std::function<void(int)> &progress = {});

    // 增量：把 sinceUsn 起的日志记录回放进 index 并推进游标（非阻塞即返，
    // BytesToWaitFor=0）。needRescan 置位 = 日志失效/卷绕，快照过期需重建；
    // mutated = 本轮索引确有变化
    bool applyDelta(FileIndex &index, quint64 &sinceUsn, bool *needRescan, bool *mutated);

    // 卷可索引性（固定盘 + NTFS）；顺带取卷序列号（快照签名用）
    static bool isIndexableVolume(QChar drive, quint64 *volumeSerial = nullptr);

    // 目录游走兜底（T-093 真机发现：本机 C/D/E/F 卷句柄非管理员 CreateFileW
    // 直接 ACCESS_DENIED，USN 全链路不可用——Everything 对非 USN 卷的同类
    // 降级思路）。不依赖卷句柄：\\?\X:\ 起 BFS 目录游走，条目 FRN 取自
    // FileIdBothDirectoryInfo 的 FileId，父指针由游走结构给出，与 $MFT 直读
    // 共用 FileIndex 存储口径；跳过 reparse 目录不下钻（防符号链接循环）。
    // 兼容模式无实时增量（卷句柄被拒读不了 USN），快照带 journalId=0 标记。
    // 返回 false = 根目录不可读（卷真不可访问）
    static bool enumerateByWalk(QChar drive, FileIndex &index,
                                const std::function<void(int)> &progress = {});

private:
    bool queryJournalInfo(); // 刷新 journalId/lowestValidUsn/nextUsn/maxUsn
    bool enumerateMftDirect(FileIndex &index, const std::function<void(int)> &progress,
                            quint64 &count);
    bool enumerateAllUsnEnum(FileIndex &index, const std::function<void(int)> &progress);

    static void *const kInvalidHandle;
    void *m_handle = kInvalidHandle; // HANDLE（头文件不引 windows.h）
    QChar m_drive;
    quint64 m_volumeSerial = 0;
    quint64 m_journalId = 0;
    quint64 m_lowestValidUsn = 0;
    quint64 m_nextUsn = 0;
    quint64 m_maxUsn = 0;
};

// 记录解析纯函数，供 domain_tests 直测；$MFT 直读与 USN 增量的解析核心。
// 函数定义在 UsnJournal.cpp（原匿名命名空间原样搬出：内部链接测试够不着）；
// 三个参数结构完整定义在此——测试要实例化它们
namespace usn_detail {

struct DataRun
{
    quint64 lcn;
    quint64 clusters;
};

// Update Sequence Array fixup：把每扇区尾两字节的校验值换回真实数据（原地）
bool applyUsaFixups(quint8 *rec, quint32 recLen);

// 非常驻 $DATA 的 runlist 解析（压缩/稀疏 $MFT 的关键；实测真卷常碎成多 run）
bool parseDataRuns(const quint8 *attr, quint32 attrLen, std::vector<DataRun> &runs);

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
bool harvestRecordNames(const quint8 *rec, quint32 recLen, Harvested &out);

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

bool parseRecord(const quint8 *p, const quint8 *end, ParsedRecord &out);

} // namespace usn_detail

} // namespace goodybox
