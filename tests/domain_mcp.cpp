// ============================================================
// 域逻辑单元测试：MCP 能力桥工具与域工具校验
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "mcpserver/McpTools.h"
#include "mcpserver/McpModules.h"
#include "core/calendar/CalendarSettings.h"
#include "core/calendar/CalendarTaskStore.h"

class McpTests : public QObject
{
    Q_OBJECT

private slots:
    void mcp_domain_todo_tools()
    {
        // 数据目录重定向到临时目录，绝不写真实用户数据。T-138 直写制：
        // add/complete/edit/delete 直接落 tasks.json（CalendarTaskStore::set
        // 即时落盘）+ payload 带 applied/note；add 不再打 ai 标记（AI 写的=
        // 用户可见待办）；edit 支持 new_date 跨日改期。
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        McpToolResult r;
        const QString day = QStringLiteral("2026-11-30");
        // 参数校验：缺参 / 坏时间 / 坏日期 / id+match 均缺
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"), QJsonObject{}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("x")},
                            {"time", QStringLiteral("25:99")}}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_complete"),
                QJsonObject{{"date", day}}, &r));
        QVERIFY(r.isError);
        // add：带时间与提前量 → 直接落盘（payload 带 applied 与新条目 id）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("写周报")},
                            {"time", QStringLiteral("10:00")}, {"remind_minutes", 10}},
                &r));
        QVERIFY(!r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("applied")).toString(),
                 QStringLiteral("add"));
        const QString addId =
            r.payload.value(QStringLiteral("id")).toString();
        QCOMPARE(addId.size(), 16); // 批5：id 扩到 16 位 hex（对齐移动端 8 字节）
        {
            // 直写语义：条目即时在档，ai=false（T-138 起 AI 写的=用户可见）
            const CalendarTaskStore store = CalendarTaskStore::load();
            const QDate d = QDate::fromString(day, QStringLiteral("yyyy-MM-dd"));
            QCOMPARE(store.get(d).size(), 1);
            QVERIFY(!store.get(d).at(0).ai);
            QCOMPARE(store.get(d).at(0).remindMinutes, 10);
            QCOMPARE(store.get(d).at(0).time, QStringLiteral("10:00"));
        }
        // add：全天代办（无时间）也可入
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("买水果")}}, &r));
        QVERIFY(!r.isError);
        // list：两条俱全，字段齐（ai 字段输出但为 false）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QVERIFY(!r.isError);
        QString todoId;
        {
            const QJsonArray items = r.payload.value(QStringLiteral("days"))
                                         .toObject().value(day).toArray();
            QCOMPARE(items.size(), 2);
            todoId = items.at(0).toObject().value(QStringLiteral("id")).toString();
            QCOMPARE(todoId, addId); // payload 回填 id 与在档条目同源
            QCOMPARE(items.at(0).toObject().value(QStringLiteral("remind_minutes")).toDouble(), 10.0);
            QCOMPARE(items.at(0).toObject().value(QStringLiteral("time")).toString(),
                    QStringLiteral("10:00"));
            QCOMPARE(items.at(0).toObject().value(QStringLiteral("ai")).toBool(), false);
        }
        // complete by id → 直接生效 done=true；再 complete 用 match 取消完成
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_complete"),
                QJsonObject{{"date", day}, {"id", todoId}}, &r));
        QVERIFY(!r.isError);
        {
            const CalendarTaskStore store = CalendarTaskStore::load();
            const QDate d = QDate::fromString(day, QStringLiteral("yyyy-MM-dd"));
            QVERIFY(store.get(d).at(0).done);
        }
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_complete"),
                QJsonObject{{"date", day}, {"match", QStringLiteral("周报")},
                            {"done", false}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QCOMPARE(r.payload.value(QStringLiteral("days")).toObject().value(day)
                     .toArray().at(0).toObject().value(QStringLiteral("done")).toBool(), false);
        // edit：改时间（10:00 → 14:00）直接生效
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_edit"),
                QJsonObject{{"date", day}, {"id", todoId},
                            {"time", QStringLiteral("14:00")}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QCOMPARE(r.payload.value(QStringLiteral("days")).toObject().value(day)
                     .toArray().at(0).toObject().value(QStringLiteral("time")).toString(),
                QStringLiteral("14:00"));
        // edit new_date：跨日改期（T-138 新语义）——条目整条移动、保留原 id
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_edit"),
                QJsonObject{{"date", day}, {"id", todoId},
                            {"new_date", QStringLiteral("2026-12-01")}}, &r));
        QVERIFY(!r.isError);
        {
            const CalendarTaskStore store = CalendarTaskStore::load();
            const QDate src = QDate::fromString(day, QStringLiteral("yyyy-MM-dd"));
            const QDate dst = QDate(2026, 12, 1);
            QCOMPARE(store.get(src).size(), 1); // 只剩「买水果」
            QCOMPARE(store.get(dst).size(), 1); // 写周报整条移入
            QCOMPARE(store.get(dst).at(0).id, todoId); // id 保留
            QCOMPARE(store.get(dst).at(0).time, QStringLiteral("14:00"));
        }
        // delete by match → 直接生效
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_delete"),
                QJsonObject{{"date", day}, {"match", QStringLiteral("水果")}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QVERIFY(r.payload.value(QStringLiteral("days")).toObject()
                    .value(day).toArray().isEmpty());
        // 定点操作打不到的条目 → 明确报错（不静默成功）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_delete"),
                QJsonObject{{"date", day}, {"id", QStringLiteral("zzzzzzzz")}},
                &r));
        QVERIFY(r.isError);
        // settings 透传：全局默认提前量读写（0..720 钳制）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_set"),
                QJsonObject{{"remind_lead_minutes", 45}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_get"), QJsonObject{}, &r));
        QCOMPARE(r.payload.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("remind_lead_minutes")).toDouble(), 45.0);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_set"),
                QJsonObject{{"remind_lead_minutes", 99999}}, &r));
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_get"), QJsonObject{}, &r));
        QCOMPARE(r.payload.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("remind_lead_minutes")).toDouble(), 720.0);
        CalendarSettings::setDataDirOverride(QString());
    }
    void mcp_domain_todo_card_fields()
    {
        // T-095：todo_add/edit 的 title/desc 增参与 todo_list 回显；旧调用方
        // （仅 text）不变。T-138 直写制：add/edit 直接落盘。
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        McpToolResult r;
        const QString day = QStringLiteral("2026-12-01");
        // add：title+desc → text/title 同值、desc 入库（直写）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"title", QStringLiteral("写周报")},
                            {"desc", QStringLiteral("汇总本周进展，重点写阻塞项")}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QString todoId;
        {
            const QJsonArray days = r.payload.value(QStringLiteral("days")).toObject()
                                        .value(day).toArray();
            QCOMPARE(days.size(), 1);
            todoId = days.at(0).toObject().value(QStringLiteral("id")).toString();
            QCOMPARE(days.at(0).toObject().value(QStringLiteral("title")).toString(),
                     QStringLiteral("写周报"));
            QVERIFY(days.at(0).toObject().value(QStringLiteral("desc")).toString()
                        .contains(QStringLiteral("阻塞项")));
        }
        // add 兼容：仅 text（旧调用方）→ title/text 同值写入（新条目统一
        // 有 title；displayTitle 回退只服务旧磁盘档案，见存储槽）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("旧口径条目")}}, &r));
        QVERIFY(!r.isError);
        // list 回显 title/desc
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QVERIFY(!r.isError);
        const QJsonArray days = r.payload.value(QStringLiteral("days")).toObject()
                                    .value(day).toArray();
        QCOMPARE(days.size(), 2);
        QCOMPARE(days.at(0).toObject().value(QStringLiteral("title")).toString(),
                 QStringLiteral("写周报"));
        QVERIFY(days.at(0).toObject().value(QStringLiteral("desc")).toString()
                    .contains(QStringLiteral("阻塞项")));
        QCOMPARE(days.at(1).toObject().value(QStringLiteral("title")).toString(),
                 QStringLiteral("旧口径条目"));
        QCOMPARE(days.at(1).toObject().value(QStringLiteral("text")).toString(),
                 QStringLiteral("旧口径条目"));
        // edit：title 与 text 同值刷新；desc 传空串 = 清除（各自直写生效）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_edit"),
                QJsonObject{{"date", day}, {"id", todoId},
                            {"title", QStringLiteral("周报定稿")}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_edit"),
                QJsonObject{{"date", day}, {"id", todoId}, {"desc", QString()}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        const QJsonObject first = r.payload.value(QStringLiteral("days")).toObject()
                                      .value(day).toArray().at(0).toObject();
        QCOMPARE(first.value(QStringLiteral("title")).toString(), QStringLiteral("周报定稿"));
        QCOMPARE(first.value(QStringLiteral("text")).toString(), QStringLiteral("周报定稿"));
        QCOMPARE(first.value(QStringLiteral("desc")).toString(), QString());
        // add 校验：title/text 均缺 → 明确报错
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}}, &r));
        QVERIFY(r.isError);
        // edit 校验：title 显式传空 → 报错（清标题没有语义）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_edit"),
                QJsonObject{{"date", day}, {"id", todoId}, {"title", QString()}}, &r));
        QVERIFY(r.isError);
        CalendarSettings::setDataDirOverride(QString());
    }
    // ---- MCP 能力桥工具（T-074 M2）：活动数据读取 / 日报月报落盘往返 ----
    void mcp_activity_daily_streams_and_whitelist()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString monitor = dir.filePath("monitor");
        const QString date = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
        QVERIFY(QDir(monitor + "/" + date).mkpath("."));
        {
            QFile f(monitor + "/" + date + "/timeline.jsonl");
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            f.write("{\"app\":\"editor\",\"secs\":120}\n");
            f.write("{\"app\":\"browser\",\"secs\":300}\n");
            f.close();
        }
        // 单流读取
        goodybox::McpToolResult r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("timeline")}, {"date", date}});
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("ok").toBool(), true);
        QCOMPARE(r.payload.value("streams").toObject().value("timeline")
                     .toObject().value("lines").toArray().size(), 2);
        // 白名单外拒绝（防路径穿越）
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("../secret")}});
        QCOMPARE(r.isError, true);
        // 日期格式非法拒绝
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"date", QStringLiteral("../evil")}});
        QCOMPARE(r.isError, true);
    }

    // activity_daily 时间窗（T-127 批 2，P-121 根修）：since 过滤、尾部语义、
    // 单行截断、总量预算、非法 since、无时间戳行跳过
    void mcp_activity_daily_since_tail_budget()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString monitor = dir.filePath("monitor");
        const QString date = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
        QVERIFY(QDir(monitor + "/" + date).mkpath("."));
        const QDateTime base(QDate::currentDate(), QTime(8, 0));
        {
            QFile f(monitor + "/" + date + "/timeline.jsonl");
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            // 10:00/11:00/12:00 三段 + 一条无时间戳行（since 下必须跳过）
            for (int h : {10, 11, 12}) {
                const qint64 ms = QDateTime(QDate::currentDate(), QTime(h, 0)).toMSecsSinceEpoch();
                f.write(QStringLiteral("{\"start\":%1,\"end\":%2,\"app\":\"a%3\"}")
                            .arg(ms).arg(ms + 600'000).arg(h).toUtf8());
                f.write("\n");
            }
            f.write("{\"app\":\"no-time\"}\n");
            f.close();
        }

        // since=10:30 → 只留 11:00/12:00（尾部语义取最近，10:00 被滤掉、
        // 无时间戳行跳过）；first_ts/last_ts/count 回显
        goodybox::McpToolResult r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("timeline")},
                                 {"date", date},
                                 {"since", QStringLiteral("%1 10:30").arg(date)}});
        QCOMPARE(r.isError, false);
        const QJsonObject stream = r.payload.value(QStringLiteral("streams"))
                                       .toObject().value(QStringLiteral("timeline")).toObject();
        const QJsonArray lines = stream.value(QStringLiteral("lines")).toArray();
        QCOMPARE(lines.size(), 2);
        QVERIFY(lines.at(0).toString().contains(QStringLiteral("\"a11\"")));
        QVERIFY(lines.at(1).toString().contains(QStringLiteral("\"a12\"")));
        QCOMPARE(stream.value(QStringLiteral("count")).toInt(), 2);
        QCOMPARE(stream.value(QStringLiteral("truncated")).toBool(), false);
        const QString firstTs = stream.value(QStringLiteral("first_ts")).toString();
        QVERIFY(firstTs.contains(QStringLiteral(" 11:10"))); // 行时刻取 end（start+10min）
        QVERIFY(stream.value(QStringLiteral("last_ts")).toString().contains(QStringLiteral(" 12:10")));

        // 尾部语义：max_lines=1 → 只留最近一条（12:00），并标 truncated
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("timeline")},
                                 {"date", date},
                                 {"since", QStringLiteral("%1 08:00").arg(date)},
                                 {"max_lines", 1}});
        QCOMPARE(r.isError, false);
        const QJsonObject tail = r.payload.value(QStringLiteral("streams"))
                                     .toObject().value(QStringLiteral("timeline")).toObject();
        QCOMPARE(tail.value(QStringLiteral("lines")).toArray().size(), 1);
        QVERIFY(tail.value(QStringLiteral("lines")).toArray().at(0).toString()
                    .contains(QStringLiteral("\"a12\"")));
        QCOMPARE(tail.value(QStringLiteral("truncated")).toBool(), true);

        // 非法 since → err
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("timeline")},
                                 {"date", date},
                                 {"since", QStringLiteral("2026-12-06T10:30")}});
        QCOMPARE(r.isError, true);

        // 单行截断 400 字符（批 2 收紧自 2000）
        {
            QFile f(monitor + "/" + date + "/keys.jsonl");
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            const QString big = QStringLiteral("{\"ts\":%1,\"text\":\"%2\"}")
                                    .arg(QDateTime(QDate::currentDate(), QTime(9, 0)).toMSecsSinceEpoch())
                                    .arg(QString(1000, QChar('k')));
            f.write(big.toUtf8());
            f.write("\n");
            f.close();
        }
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("keys")}, {"date", date}});
        QCOMPARE(r.isError, false);
        const QString keyLine = r.payload.value(QStringLiteral("streams"))
                                    .toObject().value(QStringLiteral("keys")).toObject()
                                    .value(QStringLiteral("lines")).toArray().at(0).toString();
        QVERIFY(keyLine.size() <= 400 + 8); // 截断上限（容截断标记）

        // 总量预算：同流写入 80 行 × 400 字符 ≈ 32K > 20K → 掐最早的并标 truncated
        {
            QFile f(monitor + "/" + date + "/textlog.jsonl");
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            for (int i = 0; i < 80; ++i) {
                const qint64 ms = QDateTime(QDate::currentDate(), QTime(0, 0)).toMSecsSinceEpoch()
                    + i * 60'000;
                f.write(QStringLiteral("{\"ts\":%1,\"text\":\"%2\"}")
                            .arg(ms).arg(QString(380, QChar('t'))).toUtf8());
                f.write("\n");
            }
            f.close();
        }
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("textlog")}, {"date", date}});
        QCOMPARE(r.isError, false);
        const QJsonObject budgeted = r.payload.value(QStringLiteral("streams"))
                                         .toObject().value(QStringLiteral("textlog")).toObject();
        const QJsonArray budgetLines = budgeted.value(QStringLiteral("lines")).toArray();
        QVERIFY(budgetLines.size() < 80);
        QVERIFY(budgetLines.size() > 0);
        QCOMPARE(budgeted.value(QStringLiteral("truncated")).toBool(), true);
    }

    void mcp_digest_daily_monthly_roundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString goody = dir.filePath("goody");

        // 日报写入 → 读取往返；日历约定路径核对（dsh/daily/<date>.md）
        const QString date = QStringLiteral("2026-11-21");
        goodybox::McpToolResult r = goodybox::runWriteDailyDigest(
            goody, QJsonObject{{"date", date},
                               {"markdown", QStringLiteral("# 日报\n写了代码")}});
        QCOMPARE(r.isError, false);
        const QString written = r.payload.value("path").toString();
        QVERIFY(written.endsWith(QStringLiteral("/daily/2026-11-21.md"))); // QDir::filePath 恒正斜杠
        r = goodybox::runReadDailyDigest(goody, QJsonObject{{"date", date}});
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("exists").toBool(), true);
        QCOMPARE(r.payload.value("markdown").toString().contains(QStringLiteral("写了代码")), true);

        // 未写日期 → exists=false（合法结果非错误）
        r = goodybox::runReadDailyDigest(goody, QJsonObject{{"date", QStringLiteral("2026-11-22")}});
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("exists").toBool(), false);

        // 月报写入 → 读取往返（dsh/monthly/<yyyy-MM>.md）
        r = goodybox::runWriteMonthlyDigest(
            goody, QJsonObject{{"year", 2026}, {"month", 11},
                               {"markdown", QStringLiteral("# 11 月月报")}});
        QCOMPARE(r.isError, false);
        r = goodybox::runReadMonthlyDigest(goody, QJsonObject{{"year", 2026}, {"month", 11}});
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("markdown").toString().contains(QStringLiteral("月报")), true);

        // 非法月份拒绝
        r = goodybox::runWriteMonthlyDigest(
            goody, QJsonObject{{"year", 2026}, {"month", 13}, {"markdown", QStringLiteral("x")}});
        QCOMPARE(r.isError, true);
    }

    // ============================================================
    // MCP 域工具入参校验（runDomainTool：非法日期/空参数/路径穿越被拒。
    // 只测校验拒绝路径——各拒绝分支都在触盘/触网之前返回，不碰真实数据）
    // ============================================================
    void mcp_domain_calendar_invalid_dates()
    {
        McpToolResult r;
        // 非法日期：月/日超界（2026-13-45）、非日期串、路径穿越串 → 一律拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_tasks_get"),
                QJsonObject{{"date_start", QStringLiteral("2026-13-45")}}, &r));
        QVERIFY(r.isError);
        QVERIFY(!r.payload.value(QStringLiteral("error")).toString().isEmpty());

        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_tasks_get"),
                QJsonObject{{"date_start", QStringLiteral("not-a-date")}}, &r));
        QVERIFY(r.isError);

        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_tasks_get"),
                QJsonObject{{"date_start", QStringLiteral("../evil")}}, &r));
        QVERIFY(r.isError);

        // end 早于 start → 拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_tasks_get"),
                QJsonObject{{"date_start", QStringLiteral("2026-11-20")},
                            {"date_end", QStringLiteral("2026-11-01")}}, &r));
        QVERIFY(r.isError);

        // task_add：空参数（无 date 无 text）与不存在的日（2026-02-30）→ 拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_task_add"), QJsonObject{}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_task_add"),
                QJsonObject{{"date", QStringLiteral("2026-02-30")},
                            {"text", QStringLiteral("x")}}, &r));
        QVERIFY(r.isError);

        // task_delete：非法日期 → 拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_task_delete"),
                QJsonObject{{"date", QStringLiteral("2026-13-01")},
                            {"match", QStringLiteral("x")}}, &r));
        QVERIFY(r.isError);
    }

    // 批5 收口回归：旧日历三件（tasks_get/task_add/task_delete）保留工具名与
    // 出参口径，但读写已并入 todo_* 同一条管线——add 走 applyTodoProposal
    // （title 不再恒空）、delete 走 locateTodo 定位、读走 collectTodosByDay
    void mcp_domain_calendar_compat_entries()
    {
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        McpToolResult r;
        const QString day = QStringLiteral("2026-12-05");

        // task_add：出参仍是旧口径 {ok,id,note}（不泄露 applied），且 id 与
        // todo_* 同一生成口径（16 位 hex）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_task_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("周会")},
                            {"time", QStringLiteral("09:30")}}, &r));
        QVERIFY(!r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("ok")).toBool(), true);
        QVERIFY(!r.payload.contains(QStringLiteral("applied")));
        const QString addId = r.payload.value(QStringLiteral("id")).toString();
        QCOMPARE(addId.size(), 16);
        QVERIFY(!r.payload.value(QStringLiteral("note")).toString().isEmpty());
        {
            // 单写盘管线的直接证据：title/text 同值落库（旧实现只写 text，
            // title 恒空靠 displayTitle 回退）
            const CalendarTaskStore store = CalendarTaskStore::load();
            const QVector<CalendarTaskItem> items =
                store.get(QDate::fromString(day, QStringLiteral("yyyy-MM-dd")));
            QCOMPARE(items.size(), 1);
            QCOMPARE(items.at(0).title, QStringLiteral("周会"));
            QCOMPARE(items.at(0).text, QStringLiteral("周会"));
            QCOMPARE(items.at(0).time, QStringLiteral("09:30"));
            QCOMPARE(items.at(0).id, addId);
        }
        // 第二条同前缀文本：验证删除仍「只删第一条匹配」
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_task_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("周会续")}}, &r));
        QVERIFY(!r.isError);

        // tasks_get：出参口径不变（无 count 键），收集结果与 todo_list 逐字段
        // 全等——两工具共用同一收集实现，不再各自维护一份逐日循环
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_tasks_get"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(!r.payload.contains(QStringLiteral("count")));
        QCOMPARE(r.payload.value(QStringLiteral("from")).toString(), day);
        QCOMPARE(r.payload.value(QStringLiteral("to")).toString(), day);
        const QJsonObject daysFromTasksGet = r.payload.value(QStringLiteral("days")).toObject();
        QCOMPARE(daysFromTasksGet.value(day).toArray().size(), 2);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QVERIFY(!r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("days")).toObject(), daysFromTasksGet);

        // task_delete：locateTodo 口径 = text 子串首条；删后只剩「周会续」
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_task_delete"),
                QJsonObject{{"date", day}, {"match", QStringLiteral("周会")}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(r.payload.value(QStringLiteral("note")).toString()
                    .contains(QStringLiteral("周会")));
        {
            const CalendarTaskStore store = CalendarTaskStore::load();
            const QVector<CalendarTaskItem> items =
                store.get(QDate::fromString(day, QStringLiteral("yyyy-MM-dd")));
            QCOMPARE(items.size(), 1);
            QCOMPARE(items.at(0).text, QStringLiteral("周会续"));
        }
        // 无匹配 → 旧错误文案（不静默成功）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_task_delete"),
                QJsonObject{{"date", day}, {"match", QStringLiteral("不存在")}}, &r));
        QVERIFY(r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("error")).toString(),
                 QStringLiteral("该日期没有匹配的日程"));
        CalendarSettings::setDataDirOverride(QString());
    }

    void mcp_domain_capture_history_rejections()
    {
        McpToolResult r;
        // 截图历史 month 路径穿越/格式非法 → 拒绝（防 ../evil 拼进目录路径）
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_capture_history_list"),
                QJsonObject{{"month", QStringLiteral("../evil")}}, &r));
        QVERIFY(r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("error")).toString(),
                 QStringLiteral("month 格式应为 YYYY-MM"));

        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_capture_history_list"),
                QJsonObject{{"month", QStringLiteral("2026-1")}}, &r));
        QVERIFY(r.isError);

        // 截图搜索：空 query → 拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_capture_history_search"), QJsonObject{}, &r));
        QVERIFY(r.isError);
    }

    void mcp_domain_digest_and_translate_empty_args()
    {
        McpToolResult r;
        // digest_search：空 query / 全空白 query（先 trim 再判）→ 拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_search"), QJsonObject{}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_search"),
                QJsonObject{{"query", QStringLiteral("   ")}}, &r));
        QVERIFY(r.isError);

        // translate_text：空文本 → 拒绝（校验先于 Translator 构造，不触网）
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_translate_text"), QJsonObject{}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_translate_text"),
                QJsonObject{{"text", QStringLiteral("  ")}}, &r));
        QVERIFY(r.isError);
    }

    void mcp_domain_unknown_tool_falls_back()
    {
        // 未命中的工具名：runDomainTool 返回 false（协议层回落核心工具），不改 out
        McpToolResult r;
        QVERIFY(!goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_nonexistent_tool"), QJsonObject{}, &r));
        QVERIFY(r.payload.isEmpty());
        QVERIFY(!r.isError);
    }

    // ---- T-150 回补功能面（runDomainTool 分发）：activity_daily 增量读 +
    // digest 四件读写往返——存储根经 Paths override 重定向临时目录，不触真实数据
    void mcp_domain_cli_face_dispatch_roundtrip()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        goodybox::Paths::setDataRootOverride(tmp.path());

        // 活动夹具：monitor/<今天>/timeline.jsonl 两行（ts 一旧一新），since
        // 窗口过滤后只应剩新行（activityRowTimeMs 的 ts 语义）
        const QDate today = QDate::currentDate();
        const QString dayDir = goodybox::Paths::monitorDir() + QStringLiteral("/")
                               + today.toString(QStringLiteral("yyyy-MM-dd"));
        QDir().mkpath(dayDir);
        const qint64 oldMs = QDateTime(today, QTime(6, 0)).toMSecsSinceEpoch();
        const qint64 newMs = QDateTime(today, QTime(8, 5)).toMSecsSinceEpoch();
        {
            QFile f(dayDir + QStringLiteral("/timeline.jsonl"));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
            f.write(QStringLiteral("{\"ts\":%1}\n{\"ts\":%2}\n").arg(oldMs).arg(newMs).toUtf8());
        }
        const QString since = today.toString(QStringLiteral("yyyy-MM-dd"))
                              + QStringLiteral(" 08:00");
        goodybox::McpToolResult r;
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_activity_daily"),
                QJsonObject{{"since", since}}, &r));
        QCOMPARE(r.isError, false);
        const QJsonArray timeline = r.payload.value(QStringLiteral("streams"))
                                        .toObject()
                                        .value(QStringLiteral("timeline"))
                                        .toObject()
                                        .value(QStringLiteral("lines"))
                                        .toArray();
        QCOMPARE(timeline.size(), 1);

        // digest 四件经分发读写往返：日报落 dsh/daily/<date>.md、月报落
        // dsh/monthly/<yyyy-MM>.md（桌面日历摘要链路约定路径）
        const QString date = today.toString(QStringLiteral("yyyy-MM-dd"));
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_write_daily"),
                QJsonObject{{"date", date},
                            {"markdown", QStringLiteral("# 日报\nCLI 分发回补")}}, &r));
        QCOMPARE(r.isError, false);
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_read_daily"),
                QJsonObject{{"date", date}}, &r));
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("exists").toBool(), true);
        QCOMPARE(r.payload.value("markdown").toString().contains(QStringLiteral("CLI 分发回补")), true);

        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_write_monthly"),
                QJsonObject{{"year", today.year()}, {"month", today.month()},
                            {"markdown", QStringLiteral("# 月报")}}, &r));
        QCOMPARE(r.isError, false);
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_read_monthly"),
                QJsonObject{{"year", today.year()}, {"month", today.month()}}, &r));
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("markdown").toString().contains(QStringLiteral("月报")), true);

        goodybox::Paths::setDataRootOverride(QString());
    }

    // ---- T-120 域拆分（T-138 起九模块 stdio exe 退役，模块目录保留供
    // 内部工具设置页分组）：模块目录 / 分模块工具面 / 旧名别名 ----
    void mcp_module_split_catalog()
    {
        // 模块目录：9 个、id 唯一、中文名非空
        const auto &specs = goodybox::mcpModuleSpecs();
        QCOMPARE(specs.size(), 9);
        QSet<QString> ids;
        for (const auto &s : specs) {
            const QString id = QString::fromLatin1(s.id);
            QVERIFY(!ids.contains(id));
            ids.insert(id);
            QVERIFY(QString::fromLatin1(s.title).size() >= 2);
            QVERIFY(goodybox::mcpModuleSpec(id) != nullptr);
            QVERIFY(goodybox::mcpModuleSpec(id)->id == s.id);
        }
        QVERIFY(goodybox::mcpModuleSpec(QStringLiteral("nope")) == nullptr);

        // 全集（无过滤口径）= 31 件，且与九模块过滤结果的不重复并集全等——
        // 每件核心/域工具都恰属一个模块（拆分不丢工具）
        const QJsonArray allCore = goodybox::mcpToolDescriptors();
        const QJsonArray allDomain = goodybox::domainToolDescriptors();
        QCOMPARE(allCore.size() + allDomain.size(), 31);
        QSet<QString> allNames;
        for (const QJsonValue &v : allCore)
            allNames.insert(v.toObject().value(QStringLiteral("name")).toString());
        for (const QJsonValue &v : allDomain)
            allNames.insert(v.toObject().value(QStringLiteral("name")).toString());
        QCOMPARE(allNames.size(), 31);
        QSet<QString> unionNames;
        for (const QString &id : ids) {
            QSet<QString> perModule;
            for (const QJsonValue &v : goodybox::mcpToolDescriptors(id))
                perModule.insert(v.toObject().value(QStringLiteral("name")).toString());
            for (const QJsonValue &v : goodybox::domainToolDescriptors(id))
                perModule.insert(v.toObject().value(QStringLiteral("name")).toString());
            QVERIFY2(!perModule.isEmpty(), qUtf8Printable(QStringLiteral("模块 %1 工具面为空").arg(id)));
            for (const QString &n : perModule)
                QVERIFY2(!unionNames.contains(n),
                         qUtf8Printable(QStringLiteral("%1 同时属于两个模块").arg(n)));
            unionNames.unite(perModule);
        }
        QCOMPARE(unionNames, allNames);

        // T-150 回补回归：5 件数据工具必须暴露在 CLI 域面（T-138 曾漏登记——
        // 描述符滞留 MCP 死面、CLI 分发缺失，定时归纳任务全数「未知工具」
        // 空转烧满回合上限报 LoopError；capture_screenshot/ocr_image 需 GUI
        // 进程，合法滞留核心面，不在此列）
        const QStringList cliFaceRequired = {
            QStringLiteral("goodybox_activity_daily"),
            QStringLiteral("goodybox_digest_write_daily"),
            QStringLiteral("goodybox_digest_read_daily"),
            QStringLiteral("goodybox_digest_write_monthly"),
            QStringLiteral("goodybox_digest_read_monthly"),
        };
        QSet<QString> domainNames;
        for (const QJsonValue &v : allDomain)
            domainNames.insert(v.toObject().value(QStringLiteral("name")).toString());
        for (const QString &n : cliFaceRequired)
            QVERIFY2(domainNames.contains(n),
                     qUtf8Printable(QStringLiteral("CLI 域面缺 %1").arg(n)));

        // 改名与别名（5 件）：新名在全集、旧名不在；mcpNormalizeToolName 一一归一
        const QStringList renamed = {
            QStringLiteral("goodybox_capture_ocr_image"),
            QStringLiteral("goodybox_digest_write_daily"),
            QStringLiteral("goodybox_digest_read_daily"),
            QStringLiteral("goodybox_digest_write_monthly"),
            QStringLiteral("goodybox_digest_read_monthly"),
        };
        for (const QString &n : renamed)
            QVERIFY2(allNames.contains(n), qUtf8Printable(QStringLiteral("缺改名工具 %1").arg(n)));
        const QStringList legacy = {
            QStringLiteral("goodybox_ocr_image"),
            QStringLiteral("goodybox_write_daily_digest"),
            QStringLiteral("goodybox_read_daily_digest"),
            QStringLiteral("goodybox_write_monthly_digest"),
            QStringLiteral("goodybox_read_monthly_digest"),
        };
        for (const QString &old : legacy) {
            QVERIFY2(!allNames.contains(old), qUtf8Printable(QStringLiteral("旧名 %1 不应再暴露").arg(old)));
            const QString normalized = goodybox::mcpNormalizeToolName(old);
            QVERIFY2(allNames.contains(normalized),
                     qUtf8Printable(QStringLiteral("别名 %1 → %2 落空").arg(old, normalized)));
        }
        QCOMPARE(goodybox::mcpNormalizeToolName(QStringLiteral("goodybox_todo_list")),
                 QStringLiteral("goodybox_todo_list")); // 未改名原样返回

        // 抽查两个模块的工具面（capture=4 件含 OCR 改名；calendar=5 件全保留旧名）
        QSet<QString> capture;
        for (const QJsonValue &v : goodybox::mcpToolDescriptors(QStringLiteral("capture")))
            capture.insert(v.toObject().value(QStringLiteral("name")).toString());
        for (const QJsonValue &v : goodybox::domainToolDescriptors(QStringLiteral("capture")))
            capture.insert(v.toObject().value(QStringLiteral("name")).toString());
        QCOMPARE(capture.size(), 4);
        QVERIFY(capture.contains(QStringLiteral("goodybox_capture_screenshot")));
        QVERIFY(capture.contains(QStringLiteral("goodybox_capture_ocr_image")));
        QSet<QString> calendar;
        for (const QJsonValue &v : goodybox::domainToolDescriptors(QStringLiteral("calendar")))
            calendar.insert(v.toObject().value(QStringLiteral("name")).toString());
        QCOMPARE(calendar.size(), 5);
        QVERIFY(calendar.contains(QStringLiteral("goodybox_calendar_tasks_get")));
        QVERIFY(calendar.contains(QStringLiteral("goodybox_calendar_settings_set")));
    }
    // ---- 批 5（/optimize #2 M1）：截图临时目录保留上限 ----
    void mcp_capture_screenshot_prune()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // 12 张 png（13 位递增毫秒戳，与 runCaptureScreenshot 命名同口径）
        // + 1 张同前缀不同后缀 jpg + 1 张完全无关 png
        const qint64 baseMs = QDateTime::currentMSecsSinceEpoch();
        const QString pngName = QStringLiteral("goodybox_mcp_capture_%1.png");
        const QString jpgName = QStringLiteral("goodybox_mcp_capture_%1.jpg");
        for (int i = 0; i < 12; ++i) {
            QFile f(dir.path() + QLatin1Char('/') + pngName.arg(baseMs + i, 13, 10, QLatin1Char('0')));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("png");
        }
        const QString jpgPath = dir.path() + QLatin1Char('/') + jpgName.arg(baseMs, 13, 10, QLatin1Char('0'));
        QFile jpg(jpgPath);
        QVERIFY(jpg.open(QIODevice::WriteOnly));
        jpg.write("jpg");
        const QString otherPath = dir.path() + QStringLiteral("/unrelated.png");
        QFile other(otherPath);
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write("png");

        // 12 保留 10 → 删最旧 2 张，返回 2
        QCOMPARE(goodybox::pruneMcpCaptureTempPngs(dir.path(), 10), 2);
        const QStringList left = QDir(dir.path())
                                     .entryList(QStringList{QStringLiteral("goodybox_mcp_capture_*.png")},
                                                QDir::Files);
        QCOMPARE(left.size(), 10);
        // 最旧两张（baseMs / baseMs+1）已删，最新一张（baseMs+11）还在
        QVERIFY(!QFileInfo::exists(dir.path() + QLatin1Char('/') + pngName.arg(baseMs, 13, 10, QLatin1Char('0'))));
        QVERIFY(!QFileInfo::exists(dir.path() + QLatin1Char('/') + pngName.arg(baseMs + 1, 13, 10, QLatin1Char('0'))));
        QVERIFY(QFileInfo::exists(dir.path() + QLatin1Char('/') + pngName.arg(baseMs + 11, 13, 10, QLatin1Char('0'))));
        // 后缀不同 / 不同前缀：零误伤
        QVERIFY(QFileInfo::exists(jpgPath));
        QVERIFY(QFileInfo::exists(otherPath));

        // 10 保留 3 → 删 7 张
        QCOMPARE(goodybox::pruneMcpCaptureTempPngs(dir.path(), 3), 7);
        QCOMPARE(QDir(dir.path())
                     .entryList(QStringList{QStringLiteral("goodybox_mcp_capture_*.png")}, QDir::Files)
                     .size(),
                 3);
        // 无超额（数量 ≤ keep）→ 删 0 张
        QCOMPARE(goodybox::pruneMcpCaptureTempPngs(dir.path(), 10), 0);
    }

    // ---- 批 5（/optimize #2 M2）：T-103 外观字段进 MCP 读写面 ----
    void mcp_domain_calendar_appearance()
    {
        // 数据目录重定向到临时目录，绝不写真实用户数据
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        McpToolResult r;
        // 写路径：合法主题 gilt + 越界不透明度 150 → 落 gilt、钳制 100
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_set"),
                QJsonObject{{"appearance_theme", QStringLiteral("gilt")},
                            {"appearance_opacity", 150}}, &r));
        QVERIFY(!r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("ok")).toBool(), true);
        QCOMPARE(r.payload.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("appearance_theme")).toString(),
                 QStringLiteral("gilt"));
        QCOMPARE(r.payload.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("appearance_opacity")).toDouble(),
                 100.0);
        // 持久化一致：绕过 MCP 直读设置档
        {
            const CalendarSettings persisted = CalendarSettings::load();
            QCOMPARE(persisted.appearanceTheme, QStringLiteral("gilt"));
            QCOMPARE(persisted.appearanceOpacity, 100);
        }
        // 非法主题：主题不变（合法值全集外整段忽略），note 说明「无效已忽略」
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_set"),
                QJsonObject{{"appearance_theme", QStringLiteral("nope")}}, &r));
        QVERIFY(!r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("appearance_theme")).toString(),
                 QStringLiteral("gilt"));
        QVERIFY(r.payload.value(QStringLiteral("note")).toString()
                    .contains(QStringLiteral("无效已忽略")));
        {
            const CalendarSettings persisted = CalendarSettings::load();
            QCOMPARE(persisted.appearanceTheme, QStringLiteral("gilt"));
        }
        // 读路径：settings 含外观两键
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_get"), QJsonObject{}, &r));
        QVERIFY(!r.isError);
        const QJsonObject settings = r.payload.value(QStringLiteral("settings")).toObject();
        QVERIFY(settings.contains(QStringLiteral("appearance_theme")));
        QVERIFY(settings.contains(QStringLiteral("appearance_opacity")));
        CalendarSettings::setDataDirOverride(QString());
    }

    // ---- 批 5（/optimize #2 M3）：协议帧处理纯函数逐分支矩阵 ----
    void mcp_protocol_frame_matrix()
    {
        // stub onCall：记录 name/args，回固定 payload，isError 可切换
        QStringList seenNames;
        QList<QJsonObject> seenArgs;
        bool stubIsError = false;
        const std::function<QJsonObject(const QString &, const QJsonObject &, bool *)> stub =
            [&](const QString &name, const QJsonObject &args, bool *isError) {
                seenNames << name;
                seenArgs << args;
                *isError = stubIsError;
                return QJsonObject{{"ok", true}};
            };
        QJsonArray fakeTools;
        fakeTools.append(QJsonObject{{"name", QStringLiteral("t1")}});
        fakeTools.append(QJsonObject{{"name", QStringLiteral("t2")}});

        // 每条应答原文：单行（不含 '\n'）且带 "jsonrpc":"2.0" 信封
        const auto checkEnvelope = [](const QByteArray &out) -> bool {
            return !out.contains('\n') && out.contains("\"jsonrpc\":\"2.0\"");
        };

        QByteArray out;
        // 1) initialize 无版本 → 缺省 2025-06-18 + serverInfo goodybox
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\","
                           "\"params\":{}}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        {
            const QJsonObject resp = QJsonDocument::fromJson(out).object();
            QCOMPARE(resp.value(QStringLiteral("id")).toDouble(), 1.0);
            QCOMPARE(resp.value(QStringLiteral("result")).toObject()
                         .value(QStringLiteral("protocolVersion")).toString(),
                     QStringLiteral("2025-06-18"));
            QCOMPARE(resp.value(QStringLiteral("result")).toObject()
                         .value(QStringLiteral("serverInfo")).toObject()
                         .value(QStringLiteral("name")).toString(),
                     QStringLiteral("goodybox"));
            QVERIFY(resp.value(QStringLiteral("result")).toObject()
                        .value(QStringLiteral("capabilities")).toObject()
                        .contains(QStringLiteral("tools")));
        }
        // 2) initialize 带版本 → 原样回显
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"initialize\","
                           "\"params\":{\"protocolVersion\":\"1999-01-01\"}}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        QCOMPARE(QJsonDocument::fromJson(out).object()
                     .value(QStringLiteral("result")).toObject()
                     .value(QStringLiteral("protocolVersion")).toString(),
                 QStringLiteral("1999-01-01"));
        // 3) ping → result 为空对象
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"ping\"}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        {
            const QJsonValue rv = QJsonDocument::fromJson(out).object()
                                      .value(QStringLiteral("result"));
            QCOMPARE(rv.isObject(), true);
            QVERIFY(rv.toObject().isEmpty());
        }
        // 4) notifications/initialized（通知）→ 无应答
        out.clear();
        QVERIFY(!goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}"),
            fakeTools, stub, &out));
        QVERIFY(out.isEmpty());
        // 5) tools/list → 工具全集原样回传（2 项假数组）
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/list\"}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        QCOMPARE(QJsonDocument::fromJson(out).object()
                     .value(QStringLiteral("result")).toObject()
                     .value(QStringLiteral("tools")).toArray().size(),
                 2);
        // 6) tools/call → content[0] text 为 stub payload 的 compact 单行
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\","
                           "\"params\":{\"name\":\"goodybox_demo\",\"arguments\":"
                           "{\"k\":\"v\"}}}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        {
            const QJsonObject result = QJsonDocument::fromJson(out).object()
                                           .value(QStringLiteral("result")).toObject();
            QCOMPARE(result.value(QStringLiteral("isError")).toBool(), false);
            const QJsonObject block = result.value(QStringLiteral("content")).toArray()
                                          .at(0).toObject();
            QCOMPARE(block.value(QStringLiteral("type")).toString(), QStringLiteral("text"));
            // 花括号初始化的 QJsonObject 内含裸逗号，进 QCOMPARE 宏会被预处理
            // 拆参（C4002 连锁 C1075），先落局部量再比较
            const QJsonObject stubPayload{{"ok", true}};
            QCOMPARE(QJsonDocument::fromJson(
                         block.value(QStringLiteral("text")).toString().toUtf8()).object(),
                     stubPayload);
            // stub 确实收到 name/args
            QCOMPARE(seenNames.last(), QStringLiteral("goodybox_demo"));
            const QJsonObject stubArgs{{"k", QStringLiteral("v")}};
            QCOMPARE(seenArgs.last(), stubArgs);
        }
        // 7) tools/call isError → result.isError=true 透传
        stubIsError = true;
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\","
                           "\"params\":{\"name\":\"goodybox_demo\",\"arguments\":{}}}"),
            fakeTools, stub, &out));
        stubIsError = false;
        QVERIFY(checkEnvelope(out));
        QCOMPARE(QJsonDocument::fromJson(out).object()
                     .value(QStringLiteral("result")).toObject()
                     .value(QStringLiteral("isError")).toBool(),
                 true);
        // 8) 坏 JSON（非空行）→ -32700 且 id 为 null
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{ broken"), fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        {
            const QJsonObject resp = QJsonDocument::fromJson(out).object();
            QCOMPARE(resp.value(QStringLiteral("error")).toObject()
                         .value(QStringLiteral("code")).toDouble(),
                     -32700.0);
            QVERIFY(resp.value(QStringLiteral("id")).isNull());
        }
        // 9) 未知方法带 id=7 → -32601 且 id==7
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"bogus/method\"}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        {
            const QJsonObject resp = QJsonDocument::fromJson(out).object();
            QCOMPARE(resp.value(QStringLiteral("error")).toObject()
                         .value(QStringLiteral("code")).toDouble(),
                     -32601.0);
            QCOMPARE(resp.value(QStringLiteral("id")).toDouble(), 7.0);
        }
        // 10) 未知方法无 id（通知）→ 无应答
        out.clear();
        QVERIFY(!goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"method\":\"bogus/notify\"}"),
            fakeTools, stub, &out));
        QVERIFY(out.isEmpty());
        // 11) 空行/纯空白 → 无应答
        out.clear();
        QVERIFY(!goodybox::mcpHandleFrame(QStringLiteral("   \t"), fakeTools, stub, &out));
        QVERIFY(out.isEmpty());
        QVERIFY(!goodybox::mcpHandleFrame(QString(), fakeTools, stub, &out));
        QVERIFY(out.isEmpty());
    }
};

int runMcpTests(int argc, char *argv[])
{
    McpTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_mcp.moc"
