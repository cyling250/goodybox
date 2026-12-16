// ============================================================
// 域逻辑单元测试：agent 收件箱 / CRON / 内置任务纯函数
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "core/agentharness/AgentHarness.h"
#include "app/modules/AgentInboxModule.h" // 批4：收件表超限淘汰序纯函数直测
#include "app/modules/GahModule.h"        // 批4：DSH 清场一次性判定纯函数直测

class AgentHarnessTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- agent 收件表纯函数（T-108 M2，core/agentharness）----
    void agentHarnessInboxRoundtrip()
    {
        using namespace goodybox::agentharness;
        InboxDocument doc;
        AgentEvent e;
        e.id = QStringLiteral("evt-1");
        e.source = QStringLiteral("manual");
        e.text = QStringLiteral("检查日历");
        e.createdAtMs = 1234;
        e.status = QStringLiteral("pending");
        e.tries = 1;
        e.nextAttemptMs = 60'000;
        e.lastError = QStringLiteral("超时");
        doc.events.append(e);
        doc.bookmarks.insert(QStringLiteral("download"), 999);

        const InboxDocument back = InboxDocument::fromJson(doc.toJson());
        QCOMPARE(back.version, 1);
        QCOMPARE(back.events.size(), 1);
        QCOMPARE(back.events[0].id, e.id);
        QCOMPARE(back.events[0].text, e.text);
        QCOMPARE(back.events[0].tries, 1);
        QCOMPARE(back.events[0].nextAttemptMs, qint64(60'000));
        QCOMPARE(back.events[0].lastError, e.lastError);
        QCOMPARE(back.bookmarks.value(QStringLiteral("download")), qint64(999));

        // 坏 JSON：空版不抛（盘上坏档的 .bad 留证在 loadInboxDocument，见下）
        const InboxDocument bad = InboxDocument::fromJson(QByteArray("not-json"));
        QVERIFY(bad.events.isEmpty());
        // 无 id 残条丢弃
        const InboxDocument partial = InboxDocument::fromJson(
            QByteArrayLiteral("{\"version\":1,\"events\":[{\"source\":\"manual\"}]}"));
        QVERIFY(partial.events.isEmpty());
    }

    void agentHarnessInboxBadDocEvidence()
    {
        // R5-02：坏 inbox.json 改名 .bad 留证后空载——此前坏档原地不动，任一
        // persist（含 shutdown）都会用空档把它无证覆写掉。目录注入临时目录，
        // 绝不触碰真实 agentDataDir（CalendarTaskStore 坏档自愈同法）；
        // 三场景各自独立临时目录（.bad 按先例「留证后不删」，跨场景会串扰）
        using namespace goodybox::agentharness;

        // 场景①：坏 JSON 档 → .bad 留证 + 空档返回
        {
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            const QString path = dir.path() + QStringLiteral("/inbox.json");
            // 前置：文件缺失（首次使用）空载，不留 .bad
            bool badRenamed = true;
            const InboxDocument missing = loadInboxDocument(dir.path(), &badRenamed);
            QVERIFY(missing.events.isEmpty());
            QVERIFY(!badRenamed);
            QVERIFY(!QFileInfo::exists(path + QStringLiteral(".bad")));
            // 坏档：留证改名，证 = 原文
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("{ broken json !!");
            f.close();
            badRenamed = false;
            const InboxDocument recovered = loadInboxDocument(dir.path(), &badRenamed);
            QVERIFY(recovered.events.isEmpty());
            QVERIFY(recovered.bookmarks.isEmpty());
            QVERIFY(badRenamed);
            QVERIFY(!QFileInfo::exists(path)); // 原档已改名，后续 persist 不再覆写它
            QFile evidence(path + QStringLiteral(".bad"));
            QVERIFY(evidence.open(QIODevice::ReadOnly));
            QCOMPARE(evidence.readAll(), QByteArray("{ broken json !!"));
            evidence.close();
            // 再来一份坏档：先删旧证再改名——只留最近一份（先例 remove+rename 口径）
            QFile f2(path);
            QVERIFY(f2.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f2.write("still broken");
            f2.close();
            badRenamed = false;
            const InboxDocument again = loadInboxDocument(dir.path(), &badRenamed);
            QVERIFY(again.events.isEmpty());
            QVERIFY(badRenamed);
            QFile evidence2(path + QStringLiteral(".bad"));
            QVERIFY(evidence2.open(QIODevice::ReadOnly));
            QCOMPARE(evidence2.readAll(), QByteArray("still broken")); // 旧证被顶替
            evidence2.close();
        }

        // 场景②：合法空对象 {}——不算坏档，原地保留、空载、不产生 .bad
        {
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            const QString path = dir.path() + QStringLiteral("/inbox.json");
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("{}");
            f.close();
            bool badRenamed = true;
            const InboxDocument empty = loadInboxDocument(dir.path(), &badRenamed);
            QVERIFY(empty.events.isEmpty());
            QVERIFY(!badRenamed);
            QVERIFY(QFileInfo::exists(path));
            QVERIFY(!QFileInfo::exists(path + QStringLiteral(".bad")));
        }

        // 场景③：正常档——原样解析（events/bookmarks 往返），无 .bad
        {
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            const QString path = dir.path() + QStringLiteral("/inbox.json");
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(QStringLiteral(
                        "{\"version\":1,\"events\":[{\"id\":\"evt-1\",\"source\":\"manual\","
                        "\"text\":\"检查日历\",\"status\":\"pending\"}],"
                        "\"bookmarks\":{\"digest\":123}}")
                        .toUtf8());
            f.close();
            const InboxDocument doc = loadInboxDocument(dir.path());
            QCOMPARE(doc.events.size(), 1);
            QCOMPARE(doc.events[0].id, QStringLiteral("evt-1"));
            QCOMPARE(doc.bookmarks.value(QStringLiteral("digest")), qint64(123));
            QVERIFY(QFileInfo::exists(path));
            QVERIFY(!QFileInfo::exists(path + QStringLiteral(".bad")));
        }
    }

    void agentHarnessQueueCounts()
    {
        // 批4 O-1：设置页状态行计数纯函数——在队=pending 总数，排定=
        // nextAttemptMs>now（退避未到期，0=立即可试计入在队）；非 pending
        // 不计；空档安全。注：「待确认」来自 TS 侧 tasks.json 的 review，
        // 不属 InboxDocument 文档类型，由 GahModule 另行计数（见 .h 注释）
        using namespace goodybox::agentharness;
        const qint64 now = 1'000'000;
        InboxDocument doc;
        AgentEvent due; // 到期：nextAttemptMs=0（立即可试）
        due.id = QStringLiteral("evt-due");
        due.status = QStringLiteral("pending");
        due.nextAttemptMs = 0;
        AgentEvent backoff; // 未到期：退避中
        backoff.id = QStringLiteral("evt-backoff");
        backoff.status = QStringLiteral("pending");
        backoff.nextAttemptMs = now + 60'000;
        AgentEvent dead; // 非 pending：不计
        dead.id = QStringLiteral("evt-dead");
        dead.status = QStringLiteral("dead");
        AgentEvent done; // 非 pending：不计
        done.id = QStringLiteral("evt-done");
        done.status = QStringLiteral("done");
        doc.events = {due, backoff, dead, done};
        const AgentQueueCounts counts = queueCounts(doc, now);
        QCOMPARE(counts.queued, 2); // 总在队 = 全部 pending（含排定子集）
        QCOMPARE(counts.scheduled, 1); // 排定 = 其中退避未到期者
        // 空档安全
        const AgentQueueCounts empty = queueCounts(InboxDocument{}, now);
        QCOMPARE(empty.queued, 0);
        QCOMPARE(empty.scheduled, 0);
    }

    void agentHarnessCountReview()
    {
        // R5-05：状态行「待确认」计数收编纯函数（原 GahModule::queueSummary
        // 内联遍历）。三形态计数与内联版逐分支一致：正常档只数
        // status=="review"（精确匹配，无 title 也计）；坏 JSON 解析得空根
        // 计 0（内联版 fromJson(bad).object()["tasks"].toArray() 同为空数组）；
        // 空档 {} / tasks 键缺失 / tasks 非数组 / 非 object 条目一律 0
        using namespace goodybox::agentharness;
        const QJsonArray tasks = {
            QJsonObject{{QStringLiteral("title"), QStringLiteral("甲")},
                        {QStringLiteral("status"), QStringLiteral("review")}},
            QJsonObject{{QStringLiteral("title"), QStringLiteral("乙")},
                        {QStringLiteral("status"), QStringLiteral("pending")}},
            QJsonObject{{QStringLiteral("title"), QStringLiteral("丙")},
                        {QStringLiteral("status"), QStringLiteral("review")}},
            QJsonObject{{QStringLiteral("status"), QStringLiteral("review")}}, // 无 title 也计
            QJsonObject{{QStringLiteral("title"), QStringLiteral("丁")}},     // 无 status 不计
            QJsonValue(5), // 非 object 条目不计
        };
        QJsonObject normal;
        normal[QStringLiteral("tasks")] = tasks;
        QCOMPARE(countReview(normal), 3);
        // 坏 JSON：QJsonDocument::fromJson 失败档的 .object() 即空根 → 0
        QCOMPARE(countReview(QJsonDocument::fromJson(QByteArrayLiteral("{bad json")).object()), 0);
        // 空档 / tasks 缺失 / tasks 非数组 → 0
        QCOMPARE(countReview(QJsonObject{}), 0);
        QCOMPARE(countReview(QJsonObject{{QStringLiteral("other"), 1}}), 0);
        QCOMPARE(countReview(QJsonObject{{QStringLiteral("tasks"), QStringLiteral("not-array")}}), 0);
    }

    void agentHarnessBackoff()
    {
        using namespace goodybox::agentharness;
        QCOMPARE(nextBackoffMs(1), qint64(60'000));
        QCOMPARE(nextBackoffMs(2), qint64(5 * 60'000));
        QCOMPARE(nextBackoffMs(3), qint64(15 * 60'000));
        QVERIFY(!isDead(0));
        QVERIFY(!isDead(2));
        QVERIFY(isDead(3));
    }

    void agentHarnessOutboxPolicy()
    {
        using namespace goodybox::agentharness;
        OutboxPolicyConfig off; // 默认不启用安静时段
        QVERIFY(!inQuietHours(23, off));
        QVERIFY(notifyAllowed(23, 0, off));

        OutboxPolicyConfig wrap;
        wrap.quietStartHour = 22;
        wrap.quietEndHour = 8;
        QVERIFY(inQuietHours(23, wrap)); // 跨午夜段内
        QVERIFY(inQuietHours(3, wrap));
        QVERIFY(!inQuietHours(12, wrap));
        QVERIFY(!notifyAllowed(23, 0, wrap));
        QVERIFY(notifyAllowed(12, 0, wrap));

        OutboxPolicyConfig straight;
        straight.quietStartHour = 1;
        straight.quietEndHour = 6;
        QVERIFY(inQuietHours(1, straight));
        QVERIFY(inQuietHours(5, straight));
        QVERIFY(!inQuietHours(6, straight)); // 终点本时不静音
        QVERIFY(!inQuietHours(0, straight));

        OutboxPolicyConfig limit; // 日上限
        limit.dailyLimit = 2;
        QVERIFY(notifyAllowed(10, 1, limit));
        QVERIFY(!notifyAllowed(10, 2, limit));
    }

    void agentHarnessWakeBody()
    {
        const QByteArray body = goodybox::agentharness::wakeRequestBody(
            QStringLiteral("manual"), QStringLiteral("检查日历"));
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        QCOMPARE(o.value(QStringLiteral("source")).toString(), QStringLiteral("manual"));
        QCOMPARE(o.value(QStringLiteral("text")).toString(), QStringLiteral("检查日历"));
        // 幂等键：事件 id 贯穿投递链（GAH 端按 dedupKey 去重——月报 4 连跑实锤后补）
        const QByteArray keyed = goodybox::agentharness::wakeRequestBody(
            QStringLiteral("schedule"), QStringLiteral("月报探查"),
            QStringLiteral("evt-9"));
        const QJsonObject ko = QJsonDocument::fromJson(keyed).object();
        QCOMPARE(ko.value(QStringLiteral("dedupKey")).toString(), QStringLiteral("evt-9"));
    }

    void agentHarnessScheduleDue()
    {
        using namespace goodybox::agentharness;
        // ---- CRON 语法（T-116）：合法/非法、枚举/区间/步进、dom+dow 取或 ----
        QVERIFY(cronValid(QStringLiteral("0 * * * *")));
        QVERIFY(cronValid(QStringLiteral("*/5 9-17 * * 1-5")));
        QVERIFY(cronValid(QStringLiteral("0 4 1,15 * *")));
        QVERIFY(cronValid(QStringLiteral("30 8 1 * 1")));  // dom+dow 同受限
        QVERIFY(!cronValid(QStringLiteral("* * * *")));    // 四段
        QVERIFY(!cronValid(QStringLiteral("60 * * * *"))); // 分越界
        QVERIFY(!cronValid(QStringLiteral("* * * * 8")));  // 周越界（0-7）
        QVERIFY(!cronValid(QStringLiteral("a * * * *")));  // 非数字

        const QDateTime t(QDate(2026, 12, 2), QTime(15, 0)); // 周三
        QVERIFY(cronMatches(QStringLiteral("0 * * * *"), t));
        QVERIFY(!cronMatches(QStringLiteral("15 * * * *"), t));
        QVERIFY(cronMatches(QStringLiteral("*/15 15 * * *"), t));
        QVERIFY(!cronMatches(QStringLiteral("*/15 16 * * *"), t));
        QVERIFY(cronMatches(QStringLiteral("0 15 2 12 *"), t));
        QVERIFY(!cronMatches(QStringLiteral("0 15 3 12 *"), t));
        QVERIFY(cronMatches(QStringLiteral("0 15 1 * 3"), t));  // dom=1 或 周三 → 命中
        QVERIFY(!cronMatches(QStringLiteral("0 15 1 * 4"), t)); // dom=1 且非周四 → 不命中

        // ---- 两件套到期（T-127 批 2 改口径）：命中分钟触发、同分钟桶防重 ----
        const qint64 now = t.toMSecsSinceEpoch(); // 15:00 整（奇数小时，归纳不发）
        const ScheduleCrons crons;                 // 0 */2 * * * / 0 21 * * *
        const auto first = dueScheduledTasks(now, QHash<QString, qint64>{}, crons);
        QVERIFY(!first.digest);
        QVERIFY(!first.monthly);

        // 归纳：偶数整点命中（14:00 发、15:00 不发）；同分钟桶防重
        const QDateTime evenHour(QDate(2026, 12, 2), QTime(14, 0));
        QVERIFY(dueScheduledTasks(evenHour.toMSecsSinceEpoch(), {}, crons).digest);
        QHash<QString, qint64> firedNow;
        firedNow.insert(QStringLiteral("digest"), evenHour.toMSecsSinceEpoch());
        QVERIFY(!dueScheduledTasks(evenHour.toMSecsSinceEpoch(), firedNow, crons).digest);

        // 月报：每晚 21 点（21 非偶数，归纳同分钟不误发）
        const QDateTime nine(QDate(2026, 12, 2), QTime(21, 0));
        QVERIFY(dueScheduledTasks(nine.toMSecsSinceEpoch(), {}, crons).monthly);
        QVERIFY(!dueScheduledTasks(nine.toMSecsSinceEpoch(), {}, crons).digest);

        // 自定义 CRON：digest "0 16 * * *" → 14:00 不发、16:00 发；
        // 月报改 6 点 → 6:00 发、5:00 不发
        ScheduleCrons ev2;
        ev2.digest = QStringLiteral("0 16 * * *");
        ev2.monthly = QStringLiteral("0 6 * * *");
        const QDateTime twoPm(QDate(2026, 12, 2), QTime(14, 0));
        const QDateTime fourPm(QDate(2026, 12, 2), QTime(16, 0));
        QVERIFY(!dueScheduledTasks(twoPm.toMSecsSinceEpoch(), {}, ev2).digest);
        QVERIFY(dueScheduledTasks(fourPm.toMSecsSinceEpoch(), {}, ev2).digest);
        const QDateTime six(QDate(2026, 12, 2), QTime(6, 0));
        const QDateTime five(QDate(2026, 12, 2), QTime(5, 0));
        QVERIFY(dueScheduledTasks(six.toMSecsSinceEpoch(), {}, ev2).monthly);
        QVERIFY(!dueScheduledTasks(five.toMSecsSinceEpoch(), {}, ev2).monthly);
    }

    // ---- 内置任务 prompt 生成（T-127 批 2）：字面任务头 / 上次归纳时刻
    // 今日与跨日两分支 / 待办开关附加段与收尾裁剪 / 识别词与禁词契约 ----
    void agentHarnessBuiltinTaskText()
    {
        using namespace goodybox::agentharness;
        const QDateTime now(QDate(2026, 12, 6), QTime(21, 0));
        const qint64 nowMs = now.toMSecsSinceEpoch();
        QHash<QString, qint64> lastFired;
        lastFired.insert(QStringLiteral("digest"),
                         QDateTime(QDate(2026, 12, 6), QTime(19, 0)).toMSecsSinceEpoch());

        const QString digest = builtinTaskText(BuiltinTask::Digest, nowMs, lastFired);
        // 任务头字面值（P-109：零推理）
        QVERIFY(digest.contains(QStringLiteral("今天是 2026-12-06（当地时间，下同），不是任何其他日期。")));
        QVERIFY(digest.contains(QStringLiteral("当前时刻 21:00")));
        QVERIFY(digest.contains(QStringLiteral("上次归纳时刻：2026-12-06 19:00（本次只归纳此后的活动）")));
        QVERIFY(digest.contains(QStringLiteral("\"%GOODYBOX_CLI%\" activity_daily"))); // T-147 cmd 口径（bash 的 $VAR/单引号在 cmd 下必坏）
        QVERIFY(digest.contains(QStringLiteral("since")));
        // 开关开：待办附加段 + 收尾待办短语在；两小时口径与 memory 禁写在
        QVERIFY(digest.contains(QStringLiteral("每两小时一次")));
        QVERIFY(digest.contains(QStringLiteral("另外请顺手整理待办")));
        QVERIFY(digest.contains(QStringLiteral("直写制规则")));
        QVERIFY(digest.contains(QStringLiteral("≤10 个汉字")));
        QVERIFY(digest.contains(QStringLiteral("新增/修改了哪些待办及依据要点")));
        QVERIFY(digest.contains(QStringLiteral("不写 memory/ 文件")));
        // TS scheduleKind 契约：识别词在、禁词不在
        QVERIFY(digest.contains(QStringLiteral("定时归纳")));
        QVERIFY(!digest.contains(QStringLiteral("待办自动管理")));
        QVERIFY(!digest.contains(QStringLiteral("月报探查")));

        // 跨日分支：旧 bookmark 是昨天 → 今天 00:00
        QHash<QString, qint64> yesterday;
        yesterday.insert(QStringLiteral("digest"),
                         QDateTime(QDate(2026, 12, 5), QTime(23, 0)).toMSecsSinceEpoch());
        const QString digestCross = builtinTaskText(BuiltinTask::Digest, nowMs, yesterday);
        QVERIFY(digestCross.contains(QStringLiteral("上次归纳时刻：2026-12-06 00:00")));

        // 无 bookmark（首跑）→ 今天 00:00
        const QString digestFresh = builtinTaskText(BuiltinTask::Digest, nowMs, {});
        QVERIFY(digestFresh.contains(QStringLiteral("上次归纳时刻：2026-12-06 00:00")));

        // 月报：字面头在、原文锚点在、无归纳增量行与待办段
        const QString monthly = builtinTaskText(BuiltinTask::Monthly, nowMs, lastFired);
        QVERIFY(monthly.contains(QStringLiteral("当前时刻 21:00")));
        QVERIFY(monthly.contains(QStringLiteral("每天晚上一次")));
        QVERIFY(monthly.contains(QStringLiteral("当月月报无缺漏")));
        QVERIFY(!monthly.contains(QStringLiteral("上次归纳时刻")));
        QVERIFY(!monthly.contains(QStringLiteral("另外请顺手整理待办")));
    }

    // ---- CRON 镜像清单（R5-T06，运行 #5 批 D）：与 TS 侧
    // gah/test/cron-mirror.test.ts 逐字对齐（合法 9 + 非法 13），同一组
    // 表达式字面量两侧判定必须一致，改清单须双侧同步 ----
    void agentHarnessCronMirror()
    {
        using namespace goodybox::agentharness;
        // 合法 9 条
        QVERIFY(cronValid(QStringLiteral("* * * * *")));     // 全星：每分钟
        QVERIFY(cronValid(QStringLiteral("*/5 * * * *")));   // 步进
        QVERIFY(cronValid(QStringLiteral("0 9 * * 1-5")));   // 工作日区间
        QVERIFY(cronValid(QStringLiteral("0 4 1,15 * *")));  // 列表
        QVERIFY(cronValid(QStringLiteral("59 23 31 12 7"))); // 五段边界极值 + 周日 7（归一 0）
        QVERIFY(cronValid(QStringLiteral("0 0 * * 0")));     // 周日 0 形态（0/7 双写口径的另一侧）
        QVERIFY(cronValid(QStringLiteral("1-10,20 */2 * * *"))); // 区间列表 + 步进混合
        QVERIFY(cronValid(QStringLiteral("1-30/5 * * * *"))); // 区间步进（a-b/n）
        QVERIFY(cronValid(QStringLiteral("  0 9 * * *  "))); // 前后空白容错（两侧都按 \s+ 切段）
        // 非法 13 条
        QVERIFY(!cronValid(QStringLiteral("60 * * * *")));   // 分越界（0-59）
        QVERIFY(!cronValid(QStringLiteral("* 24 * * *")));  // 时越界（0-23）
        QVERIFY(!cronValid(QStringLiteral("* * 0 * *")));   // 日越界（1-31）
        QVERIFY(!cronValid(QStringLiteral("* * * 13 *")));  // 月越界（1-12）
        QVERIFY(!cronValid(QStringLiteral("* * * * 8")));   // 周越界（0-7）
        QVERIFY(!cronValid(QStringLiteral("* * * * 8-10"))); // 周越界区间
        QVERIFY(!cronValid(QStringLiteral("* * * *")));     // 缺段（四段）
        QVERIFY(!cronValid(QStringLiteral("* * * * * *"))); // 多段（六段）
        QVERIFY(!cronValid(QStringLiteral("@daily")));      // 简写不支持（零依赖五段解析器）
        QVERIFY(!cronValid(QStringLiteral("@hourly")));     // 简写不支持（同上）
        QVERIFY(!cronValid(QStringLiteral("")));            // 空串
        QVERIFY(!cronValid(QStringLiteral("a * * * *")));   // 非数字
        QVERIFY(!cronValid(QStringLiteral("*/0 * * * *"))); // 步进非正
    }
    // ---- 批4 测试保护网：收件表超限淘汰序（planEviction 纯函数直测） ----

    // E1 全 pending 超限：淘汰最旧（末下标）恰好一条，其余原序保留
    void agent_inbox_eviction_all_pending_oldest()
    {
        using goodybox::planEviction;
        // 按收件表现序构造（enqueue prepend：下标 0 最新、越大越旧）
        QVector<goodybox::agentharness::AgentEvent> events;
        for (int i = 0; i < 201; ++i) {
            goodybox::agentharness::AgentEvent e;
            e.status = QStringLiteral("pending");
            e.createdAtMs = 1000 + i;
            events.prepend(e); // prepend 后下标 200 = createdAt 1000（最旧）
        }
        const QVector<int> evict = planEviction(events, goodybox::kInboxMaxEvents);
        QCOMPARE(evict.size(), 1);
        QCOMPARE(evict.front(), 200); // 淘汰最旧一条
        QCOMPARE(events.at(evict.front()).createdAtMs, qint64(1000));
    }

    // E2 终态先于活事件：done/dead 无论下标新旧一律先进淘汰名单，名额有
    // 富余才轮到最旧 pending
    void agent_inbox_eviction_terminal_first()
    {
        using goodybox::planEviction;
        QVector<goodybox::agentharness::AgentEvent> events;
        for (int i = 0; i < 205; ++i) { // 下标 0 最新（createdAtMs 递减）
            goodybox::agentharness::AgentEvent e;
            e.status = QStringLiteral("pending");
            e.createdAtMs = 10000 - i;
            events.append(e);
        }
        events[150].status = QStringLiteral("done"); // 较旧终态
        events[60].status = QStringLiteral("dead");  // 较新终态
        const QVector<int> evict = planEviction(events, goodybox::kInboxMaxEvents);
        QCOMPARE(evict.size(), 5); // 超 5 条
        QVERIFY(evict.contains(150)); // 终态全在列（即便比多数 pending 新）
        QVERIFY(evict.contains(60));
        QVERIFY(evict.contains(204)); // 剩余名额给最旧 pending
        QVERIFY(evict.contains(203));
        QVERIFY(evict.contains(202));
        for (int i = 1; i < evict.size(); ++i) // 升序输出约定（调用方降序移除）
            QVERIFY(evict.at(i - 1) < evict.at(i));
    }

    // E3 恰 200 不淘汰（上界边界；含终态混布同样不淘汰）
    void agent_inbox_eviction_at_limit_boundary()
    {
        using goodybox::planEviction;
        QVector<goodybox::agentharness::AgentEvent> events;
        for (int i = 0; i < goodybox::kInboxMaxEvents; ++i) {
            goodybox::agentharness::AgentEvent e;
            e.status = QStringLiteral("pending");
            events.append(e);
        }
        QVERIFY(planEviction(events, goodybox::kInboxMaxEvents).isEmpty());
        events.last().status = QStringLiteral("done");
        QVERIFY(planEviction(events, goodybox::kInboxMaxEvents).isEmpty());
    }

    // ---- 批4：DSH 清场一次性判定（GahModule::dshSweepNeeded 纯函数直测） ----
    void gah_dsh_sweep_one_shot_decision()
    {
        // 完成标记缺失 → 执行扫描；标记已在 → 跳过（清场目标 @deepseek-ai
        // 已绝迹，清完一次即永久免扫；标记写入失败不阻断，下次启动重扫）
        QVERIFY(goodybox::dshSweepNeeded(false));
        QVERIFY(!goodybox::dshSweepNeeded(true));
    }
};

int runAgentHarnessTests(int argc, char *argv[])
{
    AgentHarnessTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_agent_harness.moc"
