#pragma once

#include <QDate>
#include <QString>
#include <QVector>

#include "core/calendar/CalendarTaskStore.h"

class QJsonObject;

namespace goodybox {

// ============================================================
// 同步协议条目与桌面映射（T-130，协议真源 server/docs/protocol.md §3）。
//
// SyncItem = 协议拍平形态（uuid/type/date/字段全集/deleted/updated_at）；
// type 一期恒为 "todo"。ai / notified 两字段是桌面本地态，永不上协议
//（ai 条目不出桌面、notified 是设备本地提醒态）。
//
// SyncEntry = 桌面任务库的拍平读取形态（日期桶 + 条目），同步域与
// CalendarTaskStore 之间的搬运结构：快照取出来是它，逐条合并回去也用它。
// ============================================================

// 同步条目（协议 wire 形态）
struct SyncItem
{
    QString uuid;
    QDate date;
    QString text;
    QString title;
    QString desc;
    bool done = false;
    QString time;           // 空 = 全天
    int remindMinutes = -1; // -1 跟随默认 / 0 不提醒 / 1..720
    QString cipher;         // E2EE v1 密文信封（"gb1:<base64>"；非空时服务端盲存）
    bool deleted = false;   // 删除墓碑
    qint64 updatedAt = 0;   // 毫秒 epoch（LWW 依据）

    // 协议 JSON ↔ 结构体（delta 形态：deleted=false 且 updated_at=0 的缺省
    // 键不写出，与桌面 tasks.json「缺键即默认」同口径，减小推送体）
    QJsonObject toJson() const;
    static SyncItem fromJson(const QJsonObject &o); // 非法字段回默认值
};

// 桌面任务库拍平条目（日期桶键 + 桌面条目）
struct SyncEntry
{
    QDate date;
    CalendarTaskItem item;
};

// SyncItem → 桌面条目字段映射（ai/notified 不在协议内，调用方按需置本地态：
// 新落条目两者取默认 false，原位更新时保留本地现值）
CalendarTaskItem syncItemToCalendar(const SyncItem &item);

// 桌面条目 → SyncItem（ai 条目必须先被调用方过滤，本函数不做 ai 判定——
// 保持纯映射单一职责；ai 过滤口径见 SyncEngine::filterVisible）
SyncItem calendarToSyncItem(const QDate &date, const CalendarTaskItem &t);

// ai 过滤（T-122 口径复用 isVisibleItem）：同步快照唯一滤网，推送侧与
// 拉取侧（防御：协议里本无 ai 字段，远端不可能带）共用
QVector<SyncEntry> filterVisible(const QVector<SyncEntry> &entries);

} // namespace goodybox
