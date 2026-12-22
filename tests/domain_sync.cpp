// ============================================================
// 域逻辑单元测试：待办云同步域逻辑
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "core/alwayson/AlwaysOnPolicy.h"
#include "core/paths/Paths.h"
#include "core/sync/E2eeCrypto.h"
#include "core/sync/SyncEngine.h" // T-130 待办云同步域逻辑（SyncTypes/SyncState 随之）
#include "core/calendar/CalendarTaskStore.h"
#include "app/ExternalSyncWatcher.h" // D3：防抖探测/对账分发抽纯决策直测

class SyncTests : public QObject
{
    Q_OBJECT

private slots:
    // ============================================================
    // ---- T-130：待办云同步域逻辑（协议真源 server/docs/protocol.md） ----
    // ============================================================

    // 条目拍平映射与协议 JSON 往返；ai 过滤唯一滤网
    void sync_types_mapping_and_filter()
    {
        CalendarTaskItem t;
        t.text = QStringLiteral("交月报");
        t.title = QStringLiteral("月报");
        t.description = QStringLiteral("含数据表");
        t.done = true;
        t.time = QStringLiteral("14:30");
        t.id = QStringLiteral("1a2b3c4d");
        t.remindMinutes = 15;
        t.notified = true; // 本地态，不上协议
        t.ai = true;       // 本地态，不上协议

        const SyncItem it = calendarToSyncItem(QDate(2026, 12, 9), t);
        QCOMPARE(it.uuid, QStringLiteral("1a2b3c4d"));
        QCOMPARE(it.date, QDate(2026, 12, 9));
        QCOMPARE(it.title, QStringLiteral("月报"));
        QCOMPARE(it.desc, QStringLiteral("含数据表"));
        QVERIFY(it.done);
        QCOMPARE(it.time, QStringLiteral("14:30"));
        QCOMPARE(it.remindMinutes, 15);
        QVERIFY(!it.deleted);

        // JSON 往返：协议字段保真
        const SyncItem back = SyncItem::fromJson(it.toJson());
        QCOMPARE(back.uuid, it.uuid);
        QCOMPARE(back.date, it.date);
        QCOMPARE(back.title, it.title);
        QCOMPARE(back.done, it.done);
        QCOMPARE(back.remindMinutes, it.remindMinutes);
        QCOMPARE(back.updatedAt, it.updatedAt);

        // 反向映射：协议字段回桌面结构（ai/notified 恒默认 false——本地态
        // 不来自协议；原位更新路径由面板槽保留现值）
        const CalendarTaskItem c = syncItemToCalendar(it);
        QCOMPARE(c.id, QStringLiteral("1a2b3c4d"));
        QCOMPARE(c.title, QStringLiteral("月报"));
        QVERIFY(!c.notified);
        QVERIFY(!c.ai);

        // filterVisible：ai 条目不进同步面（ai 条目不出桌面）
        QVector<SyncEntry> entries;
        CalendarTaskItem user;
        user.text = QStringLiteral("用户条目");
        CalendarTaskItem ghost;
        ghost.text = QStringLiteral("幽灵");
        ghost.ai = true;
        entries.append(SyncEntry{QDate(2026, 12, 9), user});
        entries.append(SyncEntry{QDate(2026, 12, 9), ghost});
        QCOMPARE(filterVisible(entries).size(), 1);
        QCOMPARE(filterVisible(entries).first().item.text, QStringLiteral("用户条目"));
    }

    // 本地变更检测（T-132 两段式）：有基线的编辑/删除检出并盖 pending 时间戳
    //（不刷新）；无基线条目进 unbaselined 不盖时间戳；notified 翻转不算变更
    void sync_detect_local_changes()
    {
        SyncState state;
        const QDate d(2026, 12, 9);

        CalendarTaskItem a;
        a.text = QStringLiteral("已有条目");
        a.id = QStringLiteral("aaaa0001");
        QVector<SyncEntry> current;
        current.append(SyncEntry{d, a});

        // 基线镜像（= 上次同步完成的副本）
        SyncItem ma = calendarToSyncItem(d, a);
        ma.updatedAt = 1000;
        state.items.insert(ma.uuid, ma);

        // 内容无变化 → 无检出；notified 翻转不是变更（不在同步面）
        const LocalDiff diff0 = detectLocalChanges(state, current, 2000);
        QVERIFY(diff0.confirmed.isEmpty() && diff0.unbaselined.isEmpty());
        QVERIFY(state.pending.isEmpty());

        // 本地修改（done 翻转）→ confirmed，pending 盖 2000
        current[0].item.done = true;
        const LocalDiff hit1 = detectLocalChanges(state, current, 2000);
        QCOMPARE(hit1.confirmed.size(), 1);
        QVERIFY(hit1.confirmed.contains(QStringLiteral("aaaa0001")));
        QCOMPARE(state.pending.value(QStringLiteral("aaaa0001")), qint64(2000));

        // 再次检测（时间已到 5000）不刷新时间戳
        detectLocalChanges(state, current, 5000);
        QCOMPARE(state.pending.value(QStringLiteral("aaaa0001")), qint64(2000));

        // 无基线条目：进 unbaselined，不盖 pending（T-132 修正核心）
        CalendarTaskItem fresh;
        fresh.text = QStringLiteral("新机子上的老条目");
        fresh.id = QStringLiteral("bbbb0002");
        current.append(SyncEntry{d, fresh});
        const LocalDiff hit2 = detectLocalChanges(state, current, 6000);
        QVERIFY(hit2.unbaselined.contains(QStringLiteral("bbbb0002")));
        QVERIFY(!hit2.confirmed.contains(QStringLiteral("bbbb0002")));
        QVERIFY(!state.pending.contains(QStringLiteral("bbbb0002")));

        // 本地删除（有基线，快照缺条）→ confirmed；镜像墓碑不重发
        state.items.insert(QStringLiteral("dead0001"), [&] {
            SyncItem gone;
            gone.uuid = QStringLiteral("dead0001");
            gone.deleted = true;
            gone.updatedAt = 500;
            return gone;
        }());
        QVector<SyncEntry> current3; // 快照为空：有基线的条目走消失检测
        const LocalDiff hit3 = detectLocalChanges(state, current3, 7000);
        QVERIFY(hit3.confirmed.contains(QStringLiteral("aaaa0001")));
        QVERIFY(!hit3.confirmed.contains(QStringLiteral("dead0001"))); // 墓碑不重发
    }

    // T-132 策略专项：A 老版本登录不得以本地为准——无基线条目与云端同 uuid
    // 冲突时，服务端版本无条件落镜像并覆盖本地，本地旧副本不得以新时间戳
    // 推送压制服务端
    void sync_fresh_baseline_server_authoritative()
    {
        SyncState state; // 镜像空 = 首次登录/状态归零
        const QDate d(2026, 12, 9);
        CalendarTaskItem staleLocal;
        staleLocal.text = QStringLiteral("A 机的旧内容");
        staleLocal.id = QStringLiteral("job00001");
        QVector<SyncEntry> current;
        current.append(SyncEntry{d, staleLocal});

        // 检测：X 进 unbaselined，绝不盖 pending
        const LocalDiff diff = detectLocalChanges(state, current, 9000);
        QVERIFY(diff.unbaselined.contains(QStringLiteral("job00001")));
        QVERIFY(state.pending.isEmpty());

        // 拉取：服务端有同 uuid 的较新版本（B 机编辑过）
        SyncItem remoteNew;
        remoteNew.uuid = QStringLiteral("job00001");
        remoteNew.date = d;
        remoteNew.text = QStringLiteral("B 机的新内容");
        remoteNew.updatedAt = 5000;
        const QVector<SyncItem> applied = applyRemoteChanges(state, {remoteNew});
        QCOMPARE(applied.size(), 1);
        QVERIFY(state.pending.isEmpty()); // 无基线条目不被 pending 保护

        // 定性：X 已进镜像 → 服务端权威生效，不产生推送
        finalizeUnbaselined(state, diff.unbaselined, 9001);
        QVERIFY(state.pending.isEmpty());
        QVERIFY(buildPushBatch(state, current, 9001).isEmpty());
        QCOMPARE(state.items.value(QStringLiteral("job00001")).text,
                 QStringLiteral("B 机的新内容"));
    }

    // T-132 策略专项：无基线条目服务端没有 = 本地真新 → finalize 后推送
    void sync_fresh_baseline_local_new_pushed()
    {
        SyncState state;
        const QDate d(2026, 12, 9);
        CalendarTaskItem mine;
        mine.text = QStringLiteral("只在 A 机存在的条目");
        mine.id = QStringLiteral("mine0001");
        QVector<SyncEntry> current;
        current.append(SyncEntry{d, mine});

        const LocalDiff diff = detectLocalChanges(state, current, 100);
        QVERIFY(diff.unbaselined.contains(QStringLiteral("mine0001")));
        // 拉取：服务端空（无远端变更可应用）
        QVERIFY(applyRemoteChanges(state, {}).isEmpty());
        // 定性：仍无镜像 → 本地真新 → pending
        finalizeUnbaselined(state, diff.unbaselined, 200);
        QCOMPARE(state.pending.value(QStringLiteral("mine0001")), qint64(200));
        const QVector<SyncItem> batch = buildPushBatch(state, current, 300);
        QCOMPARE(batch.size(), 1);
        QCOMPARE(batch.first().uuid, QStringLiteral("mine0001"));
    }

    // T-132 策略专项：离线「先增后删」不产生任何痕迹（从未上云就删除）
    void sync_offline_add_delete_no_trace()
    {
        SyncState state;
        QVector<SyncEntry> empty; // 删除后快照无此条目
        const LocalDiff diff = detectLocalChanges(state, empty, 100);
        QVERIFY(diff.confirmed.isEmpty() && diff.unbaselined.isEmpty());
        QVERIFY(state.pending.isEmpty());
        QVERIFY(buildPushBatch(state, empty, 200).isEmpty());
    }

    // T-132 策略专项：已上云条目本地删除 → 墓碑推送传播
    void sync_delete_after_sync_propagates()
    {
        SyncState state;
        const QDate d(2026, 12, 9);
        SyncItem mirror;
        mirror.uuid = QStringLiteral("gone00001");
        mirror.date = d;
        mirror.text = QStringLiteral("已同步的条目");
        mirror.updatedAt = 100;
        state.items.insert(mirror.uuid, mirror);
        QVector<SyncEntry> current; // 本地已删：快照缺条
        const LocalDiff diff = detectLocalChanges(state, current, 500);
        QVERIFY(diff.confirmed.contains(QStringLiteral("gone00001")));
        const QVector<SyncItem> batch = buildPushBatch(state, current, 600);
        QCOMPARE(batch.size(), 1);
        QVERIFY(batch.first().deleted);
        QCOMPARE(batch.first().updatedAt, qint64(600));
    }

    // 远端应用 LWW：新条目应用；陈旧跳过；本地 pending 更新跳过（镜像不动）；
    // 远端更新压过本地 pending；墓碑入累积待移除；镜像/pending 联动正确
    void sync_apply_remote_lww()
    {
        SyncState state;
        SyncItem mirror;
        mirror.uuid = QStringLiteral("aaaa0001");
        mirror.date = QDate(2026, 12, 9);
        mirror.text = QStringLiteral("旧内容");
        mirror.updatedAt = 1000;
        state.items.insert(mirror.uuid, mirror);
        state.pending.insert(QStringLiteral("aaaa0001"), 500); // 本地编辑早于远端

        SyncItem remote = mirror;
        remote.text = QStringLiteral("远端新内容");
        remote.updatedAt = 2000; // 远端晚于本地编辑(500) → 远端胜

        const QVector<SyncItem> applied = applyRemoteChanges(state, {remote});
        QCOMPARE(applied.size(), 1);
        QVERIFY(state.pending.isEmpty()); // 远端覆盖未同步本地态
        QCOMPARE(state.items.value(QStringLiteral("aaaa0001")).text,
                 QStringLiteral("远端新内容"));

        // 陈旧远端（updated_at <= 镜像）跳过
        SyncItem stale = remote;
        stale.updatedAt = 2000;
        QVERIFY(applyRemoteChanges(state, {stale}).isEmpty());
        stale.updatedAt = 1500;
        QVERIFY(applyRemoteChanges(state, {stale}).isEmpty());

        // 本地 pending 更新（编辑晚于远端）→ 跳过应用，镜像不动（保持本地
        // 变更可检出，推送批随后胜出）
        state.pending.insert(QStringLiteral("aaaa0001"), 3000);
        SyncItem remoteNewer = remote;
        remoteNewer.text = QStringLiteral("远端更新的内容");
        remoteNewer.updatedAt = 2500;
        QVERIFY(applyRemoteChanges(state, {remoteNewer}).isEmpty());
        QCOMPARE(state.items.value(QStringLiteral("aaaa0001")).text,
                 QStringLiteral("远端新内容"));

        // 远端墓碑：新 uuid 入镜像（游标推进防重拉），累积待移除（date 协议必填）
        SyncItem tomb;
        tomb.uuid = QStringLiteral("bbbb0002");
        tomb.date = QDate(2026, 12, 9);
        tomb.deleted = true;
        tomb.updatedAt = 3000;
        const QVector<SyncItem> applied2 = applyRemoteChanges(state, {tomb});
        QCOMPARE(applied2.size(), 1);
        QVERIFY(state.items.value(QStringLiteral("bbbb0002")).deleted);

        // 非法条目（uuid 空 / date 非法）整条跳过
        SyncItem bad;
        bad.updatedAt = 9999;
        bad.date = QDate(2026, 12, 9);
        QVERIFY(applyRemoteChanges(state, {bad}).isEmpty());
        bad.uuid = QStringLiteral("cccc0003");
        bad.date = QDate();
        QVERIFY(applyRemoteChanges(state, {bad}).isEmpty());
    }

    // 推送批构建与结果结算：活条目取当前内容、本地删除出墓碑、孤儿 pending
    // 清理；applied:true 写镜像清 pending，applied:false 保持待下轮拉取
    void sync_push_batch_and_commit()
    {
        SyncState state;
        const QDate d(2026, 12, 9);
        SyncItem mirror;
        mirror.uuid = QStringLiteral("aaaa0001");
        mirror.date = d;
        mirror.text = QStringLiteral("已同步");
        mirror.updatedAt = 100;
        state.items.insert(mirror.uuid, mirror);
        // cccc0003 镜像（本地删除的是已同步条目）
        state.items.insert(QStringLiteral("cccc0003"), [&] {
            SyncItem gone;
            gone.uuid = QStringLiteral("cccc0003");
            gone.date = QDate(2026, 12, 9);
            gone.text = QStringLiteral("被删的条目");
            gone.updatedAt = 100;
            return gone;
        }());
        // aaaa0001：本地修改（快照在）；bbbb0002：本地新条目（镜像无）；
        // cccc0003：本地删除（快照缺、镜像有）；dddd0004：孤儿（快照缺镜像无）
        state.pending.insert(QStringLiteral("aaaa0001"), 10);
        state.pending.insert(QStringLiteral("bbbb0002"), 10);
        state.pending.insert(QStringLiteral("cccc0003"), 10);
        state.pending.insert(QStringLiteral("dddd0004"), 10);

        // aaaa0001 当前内容 = 镜像内容的桌面形态 + 本地新文案（SyncEntry 拍平）
        CalendarTaskItem ca = syncItemToCalendar(mirror);
        ca.text = QStringLiteral("本地新文案");
        QVector<SyncEntry> current;
        CalendarTaskItem b;
        b.text = QStringLiteral("新条目");
        b.id = QStringLiteral("bbbb0002");
        current.append(SyncEntry{d, ca});
        current.append(SyncEntry{d, b});

        const QVector<SyncItem> batch = buildPushBatch(state, current, 7777);
        QCOMPARE(batch.size(), 3); // 孤儿 dddd0004 直接清理，不进批
        QVERIFY(state.pending.isEmpty() || !state.pending.contains(QStringLiteral("dddd0004")));
        const auto findInBatch = [&batch](const QString &uuid) -> const SyncItem * {
            for (const SyncItem &it : batch)
                if (it.uuid == uuid)
                    return &it;
            return nullptr;
        };
        const SyncItem *pa = findInBatch(QStringLiteral("aaaa0001"));
        QVERIFY(pa);
        QCOMPARE(pa->text, QStringLiteral("本地新文案"));
        QCOMPARE(pa->updatedAt, qint64(7777));
        QVERIFY(!pa->deleted);
        const SyncItem *pb = findInBatch(QStringLiteral("bbbb0002"));
        QVERIFY(pb && pb->text == QStringLiteral("新条目"));
        const SyncItem *pc = findInBatch(QStringLiteral("cccc0003"));
        QVERIFY(pc && pc->deleted && pc->updatedAt == 7777);

        // 结算：aaaa0001/bbbb0002 服务端接受，cccc0003 被拒（服务端有更新
        // 版本）。applied 与批按位对应，批内顺序是 QHash 迭代序（进程随机），
        // 标志必须按 uuid 生成，不能按假想顺序硬编码
        QVector<bool> appliedFlags;
        for (const SyncItem &it : batch)
            appliedFlags.append(it.uuid != QStringLiteral("cccc0003"));
        commitPushResults(state, batch, appliedFlags);
        QCOMPARE(state.items.value(QStringLiteral("aaaa0001")).text,
                 QStringLiteral("本地新文案"));
        QCOMPARE(state.items.value(QStringLiteral("bbbb0002")).updatedAt, qint64(7777));
        QVERIFY(state.pending.contains(QStringLiteral("cccc0003"))); // 保持待下轮
        QVERIFY(!state.pending.contains(QStringLiteral("aaaa0001")));
        QVERIFY(!state.pending.contains(QStringLiteral("bbbb0002")));
    }

    // 状态持久化：save/load 往返；坏档 .bad 留证后空载（不覆盖式修复）
    void sync_state_persistence_and_bad_file()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        Paths::setDataRootOverride(tmp.path()); // P-114 纪律：状态走 dataRoot 出口

        SyncState state;
        state.cursor = 42;
        SyncItem it;
        it.uuid = QStringLiteral("1a2b3c4d");
        it.date = QDate(2026, 12, 9);
        it.text = QStringLiteral("交月报");
        it.updatedAt = 1765263000000;
        state.items.insert(it.uuid, it);
        state.pending.insert(QStringLiteral("eeee0005"), 1234);
        state.save();

        const SyncState loaded = SyncState::load();
        QCOMPARE(loaded.cursor, qint64(42));
        QCOMPARE(loaded.items.value(QStringLiteral("1a2b3c4d")).text,
                 QStringLiteral("交月报"));
        QCOMPARE(loaded.pending.value(QStringLiteral("eeee0005")), qint64(1234));

        // 坏档：改名 .bad 留证 + 空载（下轮对账自愈：重拉 + 本地 diff 重推）
        const QString path = Paths::syncDir() + QStringLiteral("/state.json");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("{not-json");
        f.close();
        const SyncState recovered = SyncState::load();
        QCOMPARE(recovered.cursor, qint64(0));
        QVERIFY(recovered.items.isEmpty());
        QVERIFY(QFile::exists(path + QStringLiteral(".bad")));

        Paths::setDataRootOverride(QString());
    }

    // 对账退避阶梯（§2.5）：30s→1min→2min→5min 封顶；负数入参钳制为首次档
    void sync_reconcile_backoff_progression()
    {
        QCOMPARE(nextReconcileBackoffMs(0), 30'000);
        QCOMPARE(nextReconcileBackoffMs(1), 60'000);
        QCOMPARE(nextReconcileBackoffMs(2), 120'000);
        QCOMPARE(nextReconcileBackoffMs(3), 300'000); // 进入封顶
        QCOMPARE(nextReconcileBackoffMs(9), 300'000); // 封顶不再增长
        QCOMPARE(nextReconcileBackoffMs(-4), 30'000); // 负数：钳制，有定义行为
    }

    // 长轮询退避阶梯：5s→10s→20s→40s→60s 封顶；负数入参钳制为首次档
    void sync_longpoll_backoff_progression()
    {
        QCOMPARE(nextLongPollBackoffMs(0), 5'000);
        QCOMPARE(nextLongPollBackoffMs(1), 10'000);
        QCOMPARE(nextLongPollBackoffMs(2), 20'000);
        QCOMPARE(nextLongPollBackoffMs(3), 40'000);
        QCOMPARE(nextLongPollBackoffMs(4), 60'000);
        QCOMPARE(nextLongPollBackoffMs(12), 60'000);
        QCOMPARE(nextLongPollBackoffMs(-1), 5'000);
    }

    // 推送后游标安全推进判定：全量 applied 且游标连续才允许快进；冲突或并发空洞禁止快进
    void sync_push_cursor_advance_guard()
    {
        // 全量应用且无并发插入（10 -> 12 对应 2 条）：安全快进
        QVERIFY(canAdvanceCursorAfterPush(10, 2, {true, true}, 12));
        // 含 applied=false 冲突：禁止快进（需补拉收敛）
        QVERIFY(!canAdvanceCursorAfterPush(10, 2, {true, false}, 12));
        // 拉推之间有其他设备提交了并发 rev（10 -> 13 对应本批仅 2 条）：禁止快进
        QVERIFY(!canAdvanceCursorAfterPush(10, 2, {true, true}, 13));
        // 异常响应（长度不匹配或空批）：禁止快进
        QVERIFY(!canAdvanceCursorAfterPush(10, 2, {true}, 12));
        QVERIFY(!canAdvanceCursorAfterPush(10, 0, {}, 10));
    }

    // ============================================================
    // ---- D3 测试保护网：ExternalSyncWatcher 抽纯决策（T-147 跨端延迟
    //      桌面侧根因组件；只测纯决策，不起 watcher、不碰真实 dirty 目录） ----
    // ============================================================

    // 防抖调度决策：目录事件不携带文件名，事件到达后按固定顺序逐个探测的
    // 标记清单——三个消费标记齐、顺序锁定；退役标记（mcp.heartbeat /
    // todo-proposal.dirty）不得入列
    void externalsync_dirty_probe_schedule()
    {
        const QStringList paths = externalSyncDirtyProbePaths(QStringLiteral("D:/data/root"));
        QCOMPARE(paths.size(), 3);
        QCOMPARE(paths.at(0), QStringLiteral("D:/data/root/settings.dirty"));
        QCOMPARE(paths.at(1), QStringLiteral("D:/data/root/calendar.dirty"));
        QCOMPARE(paths.at(2), QStringLiteral("D:/data/root/box.dirty"));
    }

    // 对账触发判定矩阵：三个消费标记各映射到对应信号；无消费方标记与
    // 未知文件名返回 None（静默删除不广播）——含前缀相似名与空名边界
    void externalsync_dirty_kind_dispatch_matrix()
    {
        QCOMPARE(externalSyncDirtyKind(QStringLiteral("settings.dirty")), DirtySignal::Settings);
        QCOMPARE(externalSyncDirtyKind(QStringLiteral("calendar.dirty")), DirtySignal::Calendar);
        QCOMPARE(externalSyncDirtyKind(QStringLiteral("box.dirty")), DirtySignal::Box);
        // 无消费方：悬浮球退役（mcp.heartbeat）、提案裁决制退役（todo-proposal）
        QCOMPARE(externalSyncDirtyKind(QStringLiteral("mcp.heartbeat")), DirtySignal::None);
        QCOMPARE(externalSyncDirtyKind(QStringLiteral("todo-proposal.dirty")), DirtySignal::None);
        // 相似名/空名不误触发
        QCOMPARE(externalSyncDirtyKind(QStringLiteral("settings.dirty.bak")), DirtySignal::None);
        QCOMPARE(externalSyncDirtyKind(QString()), DirtySignal::None);
    }

    // E2EE 端到端加密核心原语：PBKDF2 派生稳定性 + AES-256-GCM 往返 + AAD/篡改拒止 + DPAPI + SyncItem 盲存往返
    void e2ee_crypto_roundtrip_and_tamper()
    {
        const QByteArray k1 = e2ee::deriveMasterKey(QStringLiteral("demo_user"), QStringLiteral("MySecret#2026"));
        const QByteArray k2 = e2ee::deriveMasterKey(QStringLiteral("  DEMO_USER "), QStringLiteral("MySecret#2026"));
        const QByteArray kOther = e2ee::deriveMasterKey(QStringLiteral("demo_user"), QStringLiteral("OtherPass#2026"));
        QCOMPARE(k1.size(), e2ee::kKeyBytes);
        QCOMPARE(k1, k2);
        QVERIFY(k1 != kOther);

        // AES-256-GCM 密文信封往返 + 随机 IV 不重复 + 错 AAD/错密钥/篡改必拒
        const QByteArray aad = QByteArrayLiteral("relay-req:job-1");
        const QByteArray plain = QByteArrayLiteral("帮我查一下今天的工作摘要");
        const QString env1 = e2ee::encryptEnvelope(k1, plain, aad);
        const QString env2 = e2ee::encryptEnvelope(k1, plain, aad);
        QVERIFY(e2ee::isEncryptedEnvelope(env1));
        QVERIFY(env1 != env2); // 每次随机 IV
        QCOMPARE(e2ee::decryptEnvelope(k1, env1, aad).value(), plain);
        QVERIFY(!e2ee::decryptEnvelope(kOther, env1, aad).has_value());
        QVERIFY(!e2ee::decryptEnvelope(k1, env1, QByteArrayLiteral("relay-req:job-2")).has_value());
        QString tampered = env1;
        tampered[tampered.size() - 2] = (tampered.at(tampered.size() - 2) == QLatin1Char('A'))
                                            ? QLatin1Char('B') : QLatin1Char('A');
        QVERIFY(!e2ee::decryptEnvelope(k1, tampered, aad).has_value());

        // Win32 DPAPI 本机密钥封装/解封
        const QString dpapi = e2ee::protectKeyDpapi(k1);
        QVERIFY(!dpapi.isEmpty());
        QCOMPARE(e2ee::unprotectKeyDpapi(dpapi), k1);

        // SyncItem 盲存加密往返：上传字段明文置空，拉回后完整还原
        SyncItem item;
        item.uuid = QStringLiteral("e2ee-todo-99");
        item.date = QDate(2026, 12, 21);
        item.title = QStringLiteral("机密评审会");
        item.desc = QStringLiteral("讨论核心架构");
        item.text = QStringLiteral("机密评审会");
        item.done = true;
        item.time = QStringLiteral("15:30");
        item.remindMinutes = 15;
        item.updatedAt = 1797864000000;

        const SyncItem wire = e2ee::encryptSyncItem(item, k1);
        QVERIFY(wire.title.isEmpty() && wire.desc.isEmpty() && wire.text.isEmpty() && wire.time.isEmpty());
        QVERIFY(e2ee::isEncryptedEnvelope(wire.cipher));
        bool ok = false;
        const SyncItem restored = e2ee::decryptSyncItem(wire, k1, &ok);
        QVERIFY(ok);
        QCOMPARE(restored.title, item.title);
        QCOMPARE(restored.desc, item.desc);
        QCOMPARE(restored.done, true);
        QCOMPARE(restored.time, item.time);
        QCOMPARE(restored.remindMinutes, 15);
        // 错口令解密失败不崩溃
        bool okBad = true;
        (void)e2ee::decryptSyncItem(wire, kOther, &okBad);
        QVERIFY(!okBad);
    }

    // Windows Always-On 守护隐私过滤与新文件白名单单测
    void alwayson_privacy_and_file_filter()
    {
        // 文件过滤：临时/未下完/Office 锁文件拦截，个人常见文档放行
        QVERIFY(!alwayson::shouldWatchFileName(QStringLiteral("report.crdownload")));
        QVERIFY(!alwayson::shouldWatchFileName(QStringLiteral("~$财务报表.docx")));
        QVERIFY(!alwayson::shouldWatchFileName(QStringLiteral("desktop.ini")));
        QVERIFY(!alwayson::shouldWatchFileName(QStringLiteral("installer.exe")));
        QVERIFY(alwayson::shouldWatchFileName(QStringLiteral("2026-12-22_合同.pdf")));
        QVERIFY(alwayson::shouldWatchFileName(QStringLiteral("会议纪要.md")));

        // 密码软件黑名单拦截
        QVERIFY(alwayson::isSensitiveClipboardProcess(QStringLiteral("c:/program files/keepass/keepass.exe")));
        QVERIFY(alwayson::isSensitiveClipboardProcess(QStringLiteral("c:/users/u/appdata/local/1password/1password.exe")));
        QVERIFY(!alwayson::isSensitiveClipboardProcess(QStringLiteral("c:/program files/google/chrome/chrome.exe")));

        // 剪贴板敏感凭据防火墙：拦截 API Key、私钥、密码赋值、银行卡号与短碎片
        QVERIFY(!alwayson::shouldCaptureClipboardText(QStringLiteral("123456")));
        QVERIFY(!alwayson::shouldCaptureClipboardText(QStringLiteral("sk-1234567890abcdef1234567890abcdef")));
        QVERIFY(!alwayson::shouldCaptureClipboardText(QStringLiteral("password=MySuperSecretValue123456789")));
        QVERIFY(!alwayson::shouldCaptureClipboardText(QStringLiteral("6222 0210 0111 2345 678")));
        QVERIFY(!alwayson::shouldCaptureClipboardText(QStringLiteral("-----BEGIN RSA PRIVATE KEY-----\nMIIE...")));
        // 放行链接与有价值的长笔记
        QVERIFY(alwayson::shouldCaptureClipboardText(QStringLiteral("https://example.com/article/ai-memory-notes")));
        QVERIFY(alwayson::shouldCaptureClipboardText(
            QStringLiteral("明天上午十点记得和产品团队对齐下个季度的个人知识库需求清单")));
    }
};

int runSyncTests(int argc, char *argv[])
{
    SyncTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_sync.moc"
