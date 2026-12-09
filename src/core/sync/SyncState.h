#pragma once

#include <QHash>
#include <QString>

#include "core/sync/SyncTypes.h"

class QJsonObject;

namespace goodybox {

// ============================================================
// 同步状态（T-130）：游标 + 镜像基线 + 本地 pending，持久化于
// Paths::syncDir()/state.json。
//
// 三层语义（协议真源 §5）：
//   * cursor   —— 服务端账号级单调 rev 游标，拉取增量起点；
//   * items    —— 镜像基线：每 uuid「上次同步完成」的条目副本（含墓碑）。
//                 本地检测 = 当前任务库与它逐条内容 diff；远端应用判据 =
//                 updated_at 与它比较。不含 ai/notified（本地态不进协议）；
//   * pending  —— 本地未同步变更：uuid → 首次检出时刻（毫秒 epoch）。
//                 LWW 冲突判据用（pending 晚于远端 updated_at = 本地胜）。
//
// 坏档纪律与 CalendarTaskStore 同源：解析失败原档改名 .bad 留证后空载——
// 空载安全（下轮对账游标归零重拉、本地 diff 重推），绝不覆盖式修复。
// ============================================================
class SyncState
{
public:
    // 单游标（账号级）
    qint64 cursor = 0;

    // 镜像基线：uuid → 上次同步完成的条目（含墓碑）
    QHash<QString, SyncItem> items;

    // 本地未同步变更：uuid → 首次检出时刻（epoch ms）
    QHash<QString, qint64> pending;

    void clear();

    // 序列化（state.json 形态：{"version","cursor","items":{uuid:{...}},"pending":{uuid:ms}}）
    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o); // 非法键跳过；未知 version 仍尝试读

    // 落盘（QSaveFile 原子写；写失败 qWarning 留痕，与 CalendarTaskStore 同口径）。
    // 体量 = 条目级（个人待办数百条内），每轮对账收尾无条件落盘一次即可
    void save() const;
    // 读盘：文件缺失 = 首次使用空载；解析失败 = .bad 留证后空载
    static SyncState load();

private:
};

} // namespace goodybox
