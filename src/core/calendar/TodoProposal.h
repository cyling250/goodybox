#pragma once

#include <QDate>
#include <QJsonObject>
#include <QString>
#include <QVector>

#include "CalendarTaskStore.h"

namespace goodybox {

// ============================================================
// TodoProposal：AI 待办改类操作语义（T-138 直写制）。T-122 提案裁决制已随
// 「内置接口转 CLI、写入直接生效」的用户裁决退役——本单元保留为改类操作
// 的单一语义源：goodybox_todo_add/complete/delete/edit（CLI 直调）与桌面
// 共用 applyTodoProposal 完成任务库变更，调用方落盘后 touch calendar.dirty
// 唤醒面板重载（dirty 协议不变）。struct 名沿用 TodoProposal（历史语义名，
// 避免无谓的全库改名）；原提案文件协议（写/读/过期/删除）已随裁决链移除。
// ============================================================

struct TodoProposal
{
    QString id;       // 16 位 hex（CalendarTaskItem::makeId 同源；add 用）
    qint64 tsMs = 0;  // 生成时刻（审计字段，直写后仅入 payload）
    QString action;   // add / complete / delete / edit
    QDate date;       // 定位日期（必填，同各工具口径）
    QString reason;   // 可选依据（直写制下仅入 payload 供 agent 回复引用）

    // ---- add：新条目内容（语义与 goodybox_todo_add 参数一致） ----
    QString title, text, desc, time;
    int remindMinutes = -1;

    // ---- complete / delete / edit：定位现有条目 ----
    QString targetId, targetMatch; // id 优先，同 findTodoIndex 口径

    // complete 语义（默认 true=标记完成，false=取消完成）
    bool done = true;

    // edit 语义（只记录调用方传了的字段）
    bool hasTitle = false, hasDesc = false, hasTime = false;
    bool hasRemind = false, hasResetReminder = false;
    QString newTitle, newDesc, newTime;
    int newRemind = -1;
    // T-138：跨日改期（hasNewDate 且合法且 != date 时条目移动到目标日期）
    bool hasNewDate = false;
    QDate newDate;

    // 定位到的现有条目快照（payload 审计用；add 为空）
    QString beforeTitle, beforeText;
    bool beforeDone = false;
};

// 应用到 store（内存 + 经 CalendarTaskStore::set 即时落盘）：改类操作单一
// 语义源。调用方随后 touch calendar.dirty 唤醒面板重载（dirty 协议）。
//   add    → 新条目（T-138 起**不再打 ai 标记**：AI 写的=用户可见待办；
//            ai 滤网代码保留服务旧档）
//   complete/delete/edit → 按 targetId/targetMatch 定位（同 findTodoIndex）
//   edit   → hasNewDate 合法且 != date 时条目跨日移动（保留原 id）
// 定位失败/日期非法返回 false（note 带原因）
bool applyTodoProposal(CalendarTaskStore &store, const TodoProposal &p,
                       QString *note = nullptr);

} // namespace goodybox
