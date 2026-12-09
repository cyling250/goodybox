#include "SyncEngine.h"

#include <QSet>

namespace goodybox {

namespace {

// 内容比较（同步口径）：只比协议字段——ai/notified 是桌面本地态，翻转不算
// 变更（提醒扫描每次打 notified 都会写 tasks.json，逐字节比会把噪声当编辑）
bool sameContent(const SyncItem &a, const SyncItem &b)
{
    return a.date == b.date && a.text == b.text && a.title == b.title && a.desc == b.desc
           && a.done == b.done && a.time == b.time && a.remindMinutes == b.remindMinutes
           && a.deleted == b.deleted;
}

// uuid 在快照中的当前内容（缺失返回 nullptr）
const SyncEntry *findEntry(const QVector<SyncEntry> &current, const QString &uuid)
{
    for (const SyncEntry &e : current)
        if (e.item.id == uuid)
            return &e;
    return nullptr;
}

} // namespace

LocalDiff detectLocalChanges(SyncState &state, const QVector<SyncEntry> &current,
                             qint64 nowMs)
{
    LocalDiff diff;

    // 逐条比对（两段式，T-132 策略修正）：
    //   有镜像基线 + 内容不一致 → confirmed（本地真实编辑，盖 pending 时间戳）
    //   无镜像基线 → unbaselined（首同步/状态归零场景，不判归属不盖时间戳——
    //   「A 老版本登录不得以本地为准」，等拉取后由服务端版本定性）
    for (const SyncEntry &e : current) {
        const QString &uuid = e.item.id;
        if (uuid.isEmpty())
            continue; // 未补 id 的旧档条目，调用方先走 prepare 补齐
        const auto it = state.items.constFind(uuid);
        if (it == state.items.constEnd()) {
            if (!state.pending.contains(uuid))
                diff.unbaselined.insert(uuid);
            continue;
        }
        if (!sameContent(it.value(), calendarToSyncItem(e.date, e.item))) {
            diff.confirmed.insert(uuid);
            if (!state.pending.contains(uuid))
                state.pending.insert(uuid, nowMs); // 首次检出盖时间戳，此后不刷新
        }
    }

    // 消失检测（仅限有基线者）：镜像里有、快照里没有 → 本地删除 → pending。
    // 镜像墓碑不算（远端删除已同步过的痕迹，不重发）；无基线条目消失 =
    // 从未上云就本地删除 → 无痕正确，不产生任何推送
    for (auto it = state.items.constBegin(); it != state.items.constEnd(); ++it) {
        if (it.value().deleted)
            continue;
        if (!findEntry(current, it.key())) {
            diff.confirmed.insert(it.key());
            if (!state.pending.contains(it.key()))
                state.pending.insert(it.key(), nowMs);
        }
    }
    return diff;
}

void finalizeUnbaselined(SyncState &state, const QSet<QString> &unbaselined,
                         qint64 nowMs)
{
    for (const QString &uuid : unbaselined) {
        // 已被服务端覆盖（拉取时进了镜像）→ 服务端权威已生效，不动；
        // 已有 pending → 保住旧时间戳（上轮定性过，推送在途/失败重试中）；
        // 仍无镜像、无 pending = 服务端没有 = 本地真新条目 → 记 pending 待推
        if (state.items.contains(uuid) || state.pending.contains(uuid))
            continue;
        state.pending.insert(uuid, nowMs);
    }
}

QVector<SyncItem> applyRemoteChanges(SyncState &state, const QVector<SyncItem> &remote)
{
    QVector<SyncItem> toApply;
    for (const SyncItem &item : remote) {
        if (item.uuid.isEmpty() || !item.date.isValid())
            continue; // 协议防御：非法条目整条跳过（type 固定 todo，v1 不设他型）
        const auto mirrorIt = state.items.constFind(item.uuid);
        if (mirrorIt != state.items.constEnd() && item.updatedAt <= mirrorIt.value().updatedAt)
            continue; // 已同步或陈旧（updated_at 相等 = 镜像即服务端现值）

        // LWW 冲突：本地 pending 且本地编辑晚于远端编辑 → 本地胜出，跳过应用
        //（镜像不动，保持本地变更可检出；推送批随后把它推上去）
        const auto pendingIt = state.pending.constFind(item.uuid);
        if (pendingIt != state.pending.constEnd() && pendingIt.value() > item.updatedAt)
            continue;

        toApply.append(item);
        state.items.insert(item.uuid, item); // 镜像记录服务端返回版本
        state.pending.remove(item.uuid);     // 远端覆盖了本地未同步态（远端更新）
    }
    return toApply;
}

QVector<SyncItem> buildPushBatch(SyncState &state, const QVector<SyncEntry> &current,
                                 qint64 nowMs)
{
    // 键快照迭代：循环内可能清孤儿 pending，迭代中变更 QHash 会失效迭代器
    const QList<QString> pendingUuids = state.pending.keys();
    QVector<SyncItem> batch;
    batch.reserve(pendingUuids.size());
    for (const QString &uuid : pendingUuids) {
        if (const SyncEntry *e = findEntry(current, uuid)) {
            SyncItem item = calendarToSyncItem(e->date, e->item);
            item.updatedAt = nowMs; // 推送时刻（服务端有 5 分钟时钟收编护栏）
            batch.append(item);
        } else if (const auto mirrorIt = state.items.constFind(uuid);
                   mirrorIt != state.items.constEnd()) {
            SyncItem item = mirrorIt.value();
            item.deleted = true; // 本地已删且镜像知晓 → 墓碑
            item.updatedAt = nowMs;
            batch.append(item);
        } else {
            // 新条目未同步就死了：无内容无墓碑价值，孤儿 pending 直接清掉
            //（不进批；避免 state 无界增长）
            state.pending.remove(uuid);
        }
    }
    return batch;
}

void commitPushResults(SyncState &state, const QVector<SyncItem> &pushed,
                       const QVector<bool> &applied)
{
    const int n = qMin(pushed.size(), applied.size());
    for (int i = 0; i < n; ++i) {
        if (!applied.at(i))
            continue; // 服务端有更新版本：pending 保持，下轮先拉自然胜出
        state.items.insert(pushed.at(i).uuid, pushed.at(i));
        state.pending.remove(pushed.at(i).uuid);
    }
}

} // namespace goodybox
