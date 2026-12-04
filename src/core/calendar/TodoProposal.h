#pragma once

#include <QDate>
#include <QJsonObject>
#include <QString>
#include <QVector>

#include "CalendarTaskStore.h"

namespace goodybox {

// ============================================================
// TodoProposal：AI 待办提案（T-122）。goodybox_todo_add/complete/delete/
// edit 四个改类工具不再直接落盘——先生成提案（每提案一个原子 JSON 文件），
// touch todo-proposal.dirty 唤醒桌面；桌面裁决对话框逐条
//【认可】（apply 落盘）/【继续保留】（丢弃）/【其他提示】（丢弃 + 文字
// 回注 agent）后生效。协议读写/裁决执行收口本单元（mcpserver 与桌面
// 共用单一实现）；目录路径由调用方显式传入（生产 = agentDataDir/
// todo-proposals，测试 = 临时目录，core 不隐式依赖环境）。
// ============================================================

struct TodoProposal
{
    QString id;       // 8 位 hex（= 文件名主干，CalendarTaskItem::makeId 同源）
    qint64 tsMs = 0;  // 生成时刻（排序与 48h 过期清理）
    QString action;   // add / complete / delete / edit
    QDate date;       // 生效日期（必填，同各工具口径）
    QString reason;   // 提案原因（MCP 工具必填；对话框逐条展示给用户）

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

    // 定位到的现有条目快照（对话框展示「改/删/完成的是哪条」；add 为空）
    QString beforeTitle, beforeText;
    bool beforeDone = false;

    QJsonObject toJson() const;
    static TodoProposal fromJson(const QJsonObject &o);
};

// 追加提案：原子单文件写 <dir>/<id>.json；返回 false = 写盘失败。
// touch todo-proposal.dirty 由调用方做（MCP handler 有 dataRoot，桌面无此步）
bool writeTodoProposal(const QString &dir, const TodoProposal &p);

// 读取全部待裁决提案（按 tsMs 升序 = 文件名字典序不稳定，显式排序）；
// 顺带清理超期件（默认 48h：agent 不在、用户未裁决的陈年提案自动作废）
QVector<TodoProposal> readTodoProposals(const QString &dir,
                                        qint64 expireMs = 48 * 3600 * 1000);

// 裁决【认可】：把提案应用到 store（内存），**不落盘不 touch**——调用方
// 统一 save + touch calendar.dirty（与既有 dirty 协议同口径）。
//   add    → 新条目强制 ai=true（T-122 口径：MCP 来源即 AI）
//   complete/delete/edit → 按 targetId/targetMatch 定位（同 findTodoIndex）
// 定位失败/日期非法返回 false（note 带原因，对话框可就地提示）
bool applyTodoProposal(CalendarTaskStore &store, const TodoProposal &p,
                       QString *note = nullptr);

// 裁决落定（认可/保留/其他提示皆然）：移除提案文件；文件不存在也幂等成功
void removeTodoProposal(const QString &dir, const QString &id);

} // namespace goodybox
