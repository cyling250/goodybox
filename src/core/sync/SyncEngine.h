#pragma once

#include "core/sync/SyncState.h"

#include <QSet>

namespace goodybox {

// ============================================================
// 同步域纯逻辑（T-130 初版 / T-132 策略修正，可单测）。
// 全部函数无 IO 无时钟读取——时刻一律由调用方传入（nowMs），持久化由
// SyncState 承担，本头文件只做推导。
//
// 对账模型（协议真源 server/docs/protocol.md §5，T-132 修订）：
//   镜像基线（state.items）= 上次同步完成时每 uuid 的条目副本（含墓碑）。
//   本地检测两段式——
//     * 有基线（uuid 在镜像）：内容不一致/消失 = 本地真实编辑 → pending
//       （盖首次检出时刻 ≈ 编辑时刻，LWW 依据）；
//     * 无基线（uuid 不在镜像，首同步/状态归零场景）：【不判归属、不盖
//       时间戳】→ unbaselined，等拉取后定性——服务端有该 uuid 则以服务端
//       版本覆盖（「A 老版本登录不得以本地为准」，服务端副本有真实时间
//       溯源）；服务端没有 = 本地真新条目 → finalizeUnbaselined 记 pending
//       推送。
//   应用远端 = updated_at 大于镜像才动；pending 更新的条目本地胜出跳过应用；
//   推送批 = pending 条目按当前内容（或墓碑）+ updated_at=推送时刻。
// ============================================================

// 本地变更检测：返回 confirmed（有基线的真实本地变更，已记 pending）与
// unbaselined（无基线条目，待拉取后定性）。ai 条目必须已由快照侧过滤
//（filterVisible）。快照中 id 为空的条目跳过（调用方先经 calendarSyncPrepare
// 补 id）。
struct LocalDiff
{
    QSet<QString> confirmed;
    QSet<QString> unbaselined;
};

LocalDiff detectLocalChanges(SyncState &state, const QVector<SyncEntry> &current,
                             qint64 nowMs);

// 拉取应用后定性：unbaselined 中仍无镜像基线的 uuid = 服务端不存在 = 本地
// 真新条目 → 记 pending（盖 nowMs）。已被服务端覆盖（拉取时进了镜像）的
// 不动；已有 pending 的不动（保住旧时间戳）。
void finalizeUnbaselined(SyncState &state, const QSet<QString> &unbaselined,
                         qint64 nowMs);

// 应用远端变更（拉取侧）。逐条判定：
//   * uuid/date 非法（协议防御）→ 跳过；
//   * updated_at <= 镜像 → 已同步或陈旧 → 跳过；
//   * pending 存在且 pending 时刻 > 远端 updated_at → 本地编辑更新 → 跳过
//    （本地版本随后推送胜出；镜像不动，保持本地变更可检出）；
//   * 其余 → 应用（墓碑 = 从任务库移除；活条目 = 按协议字段原位覆盖或插入，
//     ai/notified 两个本地态在原位更新时保留现值、新插入取默认），
//     并更新镜像（记录服务端返回版本）、清该条 pending。
//     注意：无基线条目（unbaselined）不在 pending 保护之列——服务端版本
//     无条件落镜像并覆盖本地，实现「A 老版本不得以本地为准」。
// 返回需要写进任务库的条目列表（墓碑以 deleted=true 表达）；空列表 = 无需写库。
QVector<SyncItem> applyRemoteChanges(SyncState &state, const QVector<SyncItem> &remote);

// 构建推送批：pending 全集 → 活条目取当前快照内容（快照缺该 uuid = 本地已删，
// 出墓碑），updated_at 盖推送时刻 nowMs。从未同步成功的新条目就死了 → 不出
// 墓碑直接清孤儿 pending（服务端无从知晓，无需墓碑）。
QVector<SyncItem> buildPushBatch(SyncState &state, const QVector<SyncEntry> &current,
                                 qint64 nowMs);

// 结算推送结果（与推送批按序一一对应）：
//   applied=true  → 条目写入镜像（含墓碑）、清 pending；
//   applied=false → 服务端有更新版本，保持 pending（下轮先拉自然胜出）。
void commitPushResults(SyncState &state, const QVector<SyncItem> &pushed,
                       const QVector<bool> &applied);

// ---- 对账失败退避（设计 §2.5：网络错误指数退避，401 不退避）----
// tries = 本次失败前已连续失败次数（0 = 首次失败），返回下次对账的冷却毫秒：
// 30s→1min→2min→5min 封顶。401 是确定性失效（重试无意义），由调用方
// handleAuthLost 清 token 后门控拦截，不进本函数。负数入参按 0 钳制（首次
// 失败档），有定义行为。无 IO 无时钟，纯推导可单测。
inline int nextReconcileBackoffMs(int tries)
{
    if (tries <= 0)
        return 30'000;
    if (tries == 1)
        return 60'000;
    if (tries == 2)
        return 2 * 60'000;
    return 5 * 60'000; // ≥3 次失败封顶 5 分钟
}

// ---- 长轮询失败退避（唤醒通道：5s→10s→20s→40s→60s 封顶）----
// tries = 本次失败前已连续失败次数（0 = 首次失败）；仅在成功回包或重新启用时归零。
inline int nextLongPollBackoffMs(int tries)
{
    if (tries <= 0)
        return 5'000;
    if (tries == 1)
        return 10'000;
    if (tries == 2)
        return 20'000;
    if (tries == 3)
        return 40'000;
    return 60'000; // ≥4 次失败封顶 60 秒
}

// ---- 推送后游标安全推进判定 ----
// 仅当本批全量 applied=true 且服务端返回游标恰好等于 cursorBefore + batchSize 时，
// 才能确定 (cursorBefore, serverCursor] 区间内没有其他设备的并发写入，安全快进游标
// 以消除回声拉取；否则禁止推进游标（应触发补拉收敛并发变更或冲突条目）。
inline bool canAdvanceCursorAfterPush(qint64 cursorBefore, int batchSize,
                                      const QVector<bool> &applied,
                                      qint64 serverCursor)
{
    if (batchSize <= 0 || applied.size() != batchSize)
        return false;
    for (bool ok : applied) {
        if (!ok)
            return false;
    }
    return serverCursor == cursorBefore + batchSize;
}

} // namespace goodybox
