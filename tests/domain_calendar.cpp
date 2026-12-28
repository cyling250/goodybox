// ============================================================
// 域逻辑单元测试：桌面日历——农历 / 布局 / 任务存储 / 设置 / 提醒调度 / 日历主题 token
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "core/calendar/CalendarLayout.h"
#include "core/calendar/CalendarSettings.h"
#include "core/calendar/CalendarTheme.h"
#include "core/calendar/CalendarTaskStore.h"
#include "core/calendar/ChineseCalendar.h"
#include "core/calendar/TodoProposal.h"
#include "core/calendar/TodoScheduler.h"

class CalendarTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- T-089：代办三色状态判定（白等待/绿完成/红超时；完成态优先） ----
    void todo_visual_state_matrix()
    {
        const QDate today(2026, 11, 30);
        const QTime now(15, 0, 0);
        CalendarTaskItem plain; // 无时间未完成
        plain.text = QStringLiteral("全天代办");

        // done 恒绿（含往日、含带时间）
        CalendarTaskItem doneItem;
        doneItem.text = QStringLiteral("x");
        doneItem.done = true;
        QCOMPARE(todoVisualState(doneItem, today, today, now), TodoVisualState::Done);
        QCOMPARE(todoVisualState(doneItem, today.addDays(-3), today, now),
                 TodoVisualState::Done);

        // 往日未完成 → 红
        CalendarTaskItem past;
        past.text = QStringLiteral("x");
        QCOMPARE(todoVisualState(past, today.addDays(-1), today, now),
                 TodoVisualState::Overdue);
        QCOMPARE(todoVisualState(past, today.addDays(-30), today, now),
                 TodoVisualState::Overdue);

        // 今天带时间：未到点 = 白，过点 = 红
        CalendarTaskItem timed;
        timed.text = QStringLiteral("x");
        timed.time = QStringLiteral("14:00");
        QCOMPARE(todoVisualState(timed, today, today, QTime(13, 59, 0)),
                 TodoVisualState::Waiting);
        QCOMPARE(todoVisualState(timed, today, today, QTime(14, 0, 0)),
                 TodoVisualState::Waiting); // 恰到点不算超时（严格小于）
        QCOMPARE(todoVisualState(timed, today, today, QTime(14, 0, 1)),
                 TodoVisualState::Overdue);
        // 今天无时间 = 全天等待
        QCOMPARE(todoVisualState(plain, today, today, now), TodoVisualState::Waiting);
        // 未来日期 = 白（done 已验绿）
        QCOMPARE(todoVisualState(plain, today.addDays(2), today, now),
                 TodoVisualState::Waiting);
        // 坏时间串当无时间处理
        CalendarTaskItem badTime;
        badTime.text = QStringLiteral("x");
        badTime.time = QStringLiteral("25:99");
        QCOMPARE(todoVisualState(badTime, today, today, now), TodoVisualState::Waiting);
    }
    // ============================================================
    // T-054：桌面日历（照搬 rlqd 复刻）——农历引擎 / 布局 / 存储 / 设置
    // ============================================================

    // 节日锚点（solarlunar 权威库逐日真值校验，见 temp_scripts/script_gen_lunar_truth.js）
    void chinese_calendar_festival_anchors()
    {
        QCOMPARE(ChineseCalendar::festival(QDate(2020, 1, 25)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2024, 2, 10)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2025, 1, 29)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 2, 17)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2027, 2, 6)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2028, 1, 26)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2025, 10, 6)), QStringLiteral("中秋节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 9, 25)), QStringLiteral("中秋节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2024, 6, 10)), QStringLiteral("端午节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2025, 5, 31)), QStringLiteral("端午节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 6, 19)), QStringLiteral("端午节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2025, 2, 12)), QStringLiteral("元宵节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2025, 1, 28)), QStringLiteral("除夕"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 2, 16)), QStringLiteral("除夕"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 10, 1)), QStringLiteral("国庆节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 12, 25)), QStringLiteral("圣诞节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 11, 16)), QString());
    }

    void chinese_calendar_lunar_dates_and_labels()
    {
        int y = 0, m = 0, d = 0;
        QVERIFY(ChineseCalendar::getLunar(QDate(2026, 11, 16), &y, &m, &d));
        QCOMPARE(y, 2026);
        QCOMPARE(m, 10);
        QCOMPARE(d, 8);
        QCOMPARE(ChineseCalendar::lunarMonthName(QDate(2026, 11, 16)), QStringLiteral("十月"));
        QCOMPARE(ChineseCalendar::lunarDayName(QDate(2026, 11, 16)), QStringLiteral("初八"));
        // 闰月真值：2020 闰四月 / 2023 闰二月 / 2025 闰六月
        QVERIFY(ChineseCalendar::isLeapLunarMonth(QDate(2020, 5, 23)));
        QCOMPARE(ChineseCalendar::lunarMonthName(QDate(2020, 5, 23)), QStringLiteral("闰四月"));
        QCOMPARE(ChineseCalendar::lunarDayName(QDate(2020, 5, 23)), QStringLiteral("初一"));
        QVERIFY(ChineseCalendar::isLeapLunarMonth(QDate(2023, 3, 22)));
        QCOMPARE(ChineseCalendar::lunarMonthName(QDate(2023, 3, 22)), QStringLiteral("闰二月"));
        QVERIFY(ChineseCalendar::isLeapLunarMonth(QDate(2025, 7, 25)));
        QCOMPARE(ChineseCalendar::lunarMonthName(QDate(2025, 7, 25)), QStringLiteral("闰六月"));
        QCOMPARE(ChineseCalendar::lunarDayName(QDate(2025, 7, 25)), QStringLiteral("初一"));
        // 月初标签（LunarMonth 类；2026-02-17 是春节走 Holiday 分支，取十一月月初）
        const DayLabel label = ChineseCalendar::dayLabel(QDate(2026, 12, 9), true);
        QCOMPARE(label.kind, DayLabelKind::LunarMonth);
        QCOMPARE(label.text, QStringLiteral("农历冬月"));
        // 节气优先于节日/农历
        const DayLabel termLabel = ChineseCalendar::dayLabel(QDate(2026, 11, 7), true);
        QCOMPARE(termLabel.kind, DayLabelKind::SolarTerm);
        QCOMPARE(termLabel.text, QStringLiteral("立冬"));
        const DayLabel festLabel = ChineseCalendar::dayLabel(QDate(2026, 10, 1), true);
        QCOMPARE(festLabel.kind, DayLabelKind::Holiday);
        QCOMPARE(festLabel.text, QStringLiteral("国庆节"));
        // showLunar=false 时普通日不产农历文案
        const DayLabel plain = ChineseCalendar::dayLabel(QDate(2026, 11, 20), false);
        QVERIFY(plain.text.isEmpty());
        // 出表日期不崩溃且返回空
        int y2 = 0, m2 = 0, d2 = 0;
        QVERIFY(!ChineseCalendar::getLunar(QDate(1899, 12, 31), &y2, &m2, &d2));
        QCOMPARE(y2, 0);
    }

    void chinese_calendar_solar_terms_2026()
    {
        // rlqd 同款分钟级近似公式在 2026 年的 24 个节气（与 C# 公式逐日比对）
        const QVector<QPair<QDate, QString>> expected = {
            { QDate(2026, 1, 5), QStringLiteral("小寒") },
            { QDate(2026, 1, 20), QStringLiteral("大寒") },
            { QDate(2026, 2, 4), QStringLiteral("立春") },
            { QDate(2026, 2, 18), QStringLiteral("雨水") },
            { QDate(2026, 3, 5), QStringLiteral("惊蛰") },
            { QDate(2026, 3, 20), QStringLiteral("春分") },
            { QDate(2026, 4, 5), QStringLiteral("清明") },
            { QDate(2026, 4, 20), QStringLiteral("谷雨") },
            { QDate(2026, 5, 5), QStringLiteral("立夏") },
            { QDate(2026, 5, 21), QStringLiteral("小满") },
            { QDate(2026, 6, 6), QStringLiteral("芒种") },
            { QDate(2026, 6, 21), QStringLiteral("夏至") },
            { QDate(2026, 7, 7), QStringLiteral("小暑") },
            { QDate(2026, 7, 23), QStringLiteral("大暑") },
            { QDate(2026, 8, 7), QStringLiteral("立秋") },
            { QDate(2026, 8, 23), QStringLiteral("处暑") },
            { QDate(2026, 9, 7), QStringLiteral("白露") },
            { QDate(2026, 9, 23), QStringLiteral("秋分") },
            { QDate(2026, 10, 8), QStringLiteral("寒露") },
            { QDate(2026, 10, 23), QStringLiteral("霜降") },
            { QDate(2026, 11, 7), QStringLiteral("立冬") },
            { QDate(2026, 11, 22), QStringLiteral("小雪") },
            { QDate(2026, 12, 7), QStringLiteral("大雪") },
            { QDate(2026, 12, 22), QStringLiteral("冬至") }
        };
        for (const auto &e : expected)
            QCOMPARE(ChineseCalendar::solarTerm(e.first), e.second);
        // 非节气日为空
        QVERIFY(ChineseCalendar::solarTerm(QDate(2026, 11, 16)).isEmpty());
    }

    void chinese_calendar_iso_week_number()
    {
        // ISO 8601：2026 W1 起于 2025-12-29（周一）；2026-11-16 在第 47 周
        QCOMPARE(ChineseCalendar::weekNumber(QDate(2025, 12, 29)), 1);
        QCOMPARE(ChineseCalendar::weekNumber(QDate(2026, 1, 1)), 1);
        QCOMPARE(ChineseCalendar::weekNumber(QDate(2026, 11, 16)), 47);
        QCOMPARE(ChineseCalendar::weekNumber(QDate(2024, 12, 30)), 1); // 2025 W1
        QCOMPARE(ChineseCalendar::weekNumber(QDate(2021, 1, 1)), 53);  // 2020 W53
    }

    void calendar_layout_monday_start_and_hit_test()
    {
        // 2026-11-01 是周日 → skipPartial（首周只有一天则跳过），首格 11-02（周一）
        const CalendarLayout layout(QRect(640, 20, 1260, 795), 2026, 11);
        QCOMPARE(layout.firstCellDate, QDate(2026, 11, 2));
        QCOMPARE(layout.rows, 5);
        QCOMPARE(layout.cellDate(0, 0), QDate(2026, 11, 2));
        QCOMPARE(layout.cellDate(2, 0), QDate(2026, 11, 16));
        QCOMPARE(layout.inDisplayMonth(QDate(2026, 11, 16)), true);
        QCOMPARE(layout.inDisplayMonth(QDate(2026, 10, 31)), false);
        // 命中测试：格内命中、头部按钮命中、格外不命中
        int row = 0, col = 0;
        QDate date;
        QRect cell;
        const QRect c21 = layout.cellRect(2, 1);
        QVERIFY(layout.tryGetCell(c21.center(), &row, &col, &date, &cell));
        QCOMPARE(row, 2);
        QCOMPARE(col, 1);
        QCOMPARE(date, QDate(2026, 11, 17));
        QCOMPARE(layout.tryGetCell(QPoint(-500, -500), &row, &col, &date, &cell), false);
        QVERIFY(!layout.headerButtons.isEmpty());
        QCOMPARE(layout.headerButtons.size(), 3); // T-056 后 3 按钮（翻页+调整，其余入设置页）
        const int hit = layout.hitHeader(layout.headerButtons.at(2).center());
        QCOMPARE(hit, 2);
        QCOMPARE(layout.hitHeader(QPoint(-1, -1)), -1);
        // 周日开月的 skipPartial：2026-02-01 是周日 → 首格 02-02
        const CalendarLayout feb(QRect(0, 0, 1260, 795), 2026, 2);
        QCOMPARE(feb.firstCellDate, QDate(2026, 2, 2));
    }

    void calendar_task_store_roundtrip_and_legacy()
    {
        // 数据目录重定向到临时目录，绝不写真实用户数据
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        // 新格式 JSON 往返
        {
            CalendarTaskStore store;
            QVector<CalendarTaskItem> tasks;
            tasks.append({ QStringLiteral("写周报"), false, QStringLiteral("09:00") });
            tasks.append({ QStringLiteral("已完成的待办"), true, {} });
            store.set(QDate(2026, 11, 16), tasks);
            const QString json = store.exportJson();
            CalendarTaskStore parsed;
            QVERIFY(parsed.fromJson(json));
            const QVector<CalendarTaskItem> back = parsed.get(QDate(2026, 11, 16));
            QCOMPARE(back.size(), 2);
            QCOMPARE(back.at(0).text, QStringLiteral("写周报"));
            QCOMPARE(back.at(0).time, QStringLiteral("09:00"));
            QCOMPARE(back.at(1).done, true);
        }
        // 空列表删除键
        {
            CalendarTaskStore store;
            store.set(QDate(2026, 11, 16), { { QStringLiteral("x"), false, {} } });
            QCOMPARE(store.hasTasks(QDate(2026, 11, 16)), true);
            store.set(QDate(2026, 11, 16), {});
            QCOMPARE(store.hasTasks(QDate(2026, 11, 16)), false);
        }
        // 旧格式（DesktopCal 导出 {"All":[...]}）兼容
        {
            CalendarTaskStore store;
            QVERIFY(store.fromJson(QStringLiteral(
                "{\"All\":[{\"Key\":\"2026-11-18\",\"Value\":[{\"Text\":\"旧格式任务\","
                "\"Done\":false,\"Time\":null}]}]}")));
            const QVector<CalendarTaskItem> tasks = store.get(QDate(2026, 11, 18));
            QCOMPARE(tasks.size(), 1);
            QCOMPARE(tasks.at(0).text, QStringLiteral("旧格式任务"));
        }
        // 非日期键被忽略；非法 JSON 拒绝
        {
            CalendarTaskStore store;
            QVERIFY(store.fromJson(QStringLiteral("{\"hello\":[],\"2026-11-18\":[]}")));
            QCOMPARE(store.hasTasks(QDate(2026, 11, 18)), false);
            QVERIFY(!store.fromJson(QStringLiteral("not json")));
            QVERIFY(!store.fromJson(QStringLiteral("[1,2]")));
        }
        // 合并
        {
            CalendarTaskStore base;
            base.set(QDate(2026, 11, 18), { { QStringLiteral("原任务"), false, {} } });
            CalendarTaskStore patch;
            patch.set(QDate(2026, 11, 19), { { QStringLiteral("新任务"), false, {} } });
            base.mergeFrom(patch);
            QCOMPARE(base.get(QDate(2026, 11, 18)).size(), 1);
            QCOMPARE(base.get(QDate(2026, 11, 19)).size(), 1);
        }
        // 落盘往返（重定向下 settings.json / tasks.json 真实读写）
        {
            CalendarTaskStore store;
            store.set(QDate(2026, 11, 20), { { QStringLiteral("落盘任务"), false, {} } });
            CalendarTaskStore reloaded = CalendarTaskStore::load();
            QCOMPARE(reloaded.get(QDate(2026, 11, 20)).size(), 1);
            QCOMPARE(reloaded.get(QDate(2026, 11, 20)).at(0).text, QStringLiteral("落盘任务"));
            CalendarSettings saved;
            saved.x = 42;
            saved.save();
            QCOMPARE(CalendarSettings::load().x, 42);
        }
        CalendarSettings::setDataDirOverride(QString());
    }

    // ---- T-103 桌面日历外观设置：新键往返 + 旧档缺键兼容 + 透明度钳制 ----
    // 2026-12-10 四方向制：paper/pine/gilt/dusk，旧 id（ink/cloud/sand/
    // obsidian）由 token 表回退 paper，存储层不迁移改写
    void calendar_settings_appearance()
    {
        // JSON 直解：新键往返
        {
            CalendarSettings s;
            s.appearanceTheme = QStringLiteral("dusk");
            s.appearanceOpacity = 45;
            const QJsonObject o = s.toJson();
            CalendarSettings back;
            back.fromJson(o);
            QCOMPARE(back.appearanceTheme, QStringLiteral("dusk"));
            QCOMPARE(back.appearanceOpacity, 45);
        }
        // 旧档缺键 → 默认 paper/100
        {
            CalendarSettings back;
            back.fromJson(QJsonObject{});
            QCOMPARE(back.appearanceTheme, QStringLiteral("paper"));
            QCOMPARE(back.appearanceOpacity, 100);
        }
        // 越界值 → 20–100 钳制；旧档已存的主题 id 由渲染端回退（存储原样）
        {
            CalendarSettings back;
            back.fromJson(QJsonObject{{QStringLiteral("AppearanceOpacity"), 5},
                                      {QStringLiteral("AppearanceTheme"),
                                       QStringLiteral("gilt")}});
            QCOMPARE(back.appearanceOpacity, 20);
            QCOMPARE(back.appearanceTheme, QStringLiteral("gilt"));
            back.fromJson(QJsonObject{{QStringLiteral("AppearanceOpacity"), 999}});
            QCOMPARE(back.appearanceOpacity, 100);
        }
        // 落盘往返（重定向下真实读写）
        {
            QTemporaryDir dataDir;
            QVERIFY(dataDir.isValid());
            CalendarSettings::setDataDirOverride(dataDir.path());
            CalendarSettings saved;
            saved.appearanceTheme = QStringLiteral("dusk");
            saved.appearanceOpacity = 70;
            saved.save();
            const CalendarSettings back = CalendarSettings::load();
            QCOMPARE(back.appearanceTheme, QStringLiteral("dusk"));
            QCOMPARE(back.appearanceOpacity, 70);
            CalendarSettings::setDataDirOverride(QString());
        }
    }

    // ---- 四方向主题 token 表（2026-12-10）：四套齐全、明暗两套、锚点色、
    // 新增周末列/待办三色字段、未知 id（含旧 id）回退 paper ----
    void calendar_theme_four_directions()
    {
        const QStringList ids = calendarThemeIds();
        QCOMPARE(ids.size(), 4);
        QVERIFY(ids.contains(QStringLiteral("paper")));
        QVERIFY(ids.contains(QStringLiteral("pine"))); // id 沿用承接老松烟用户
        QVERIFY(ids.contains(QStringLiteral("gilt")));
        QVERIFY(ids.contains(QStringLiteral("dusk")));
        // 方向锚点（深色套）：宣纸墨朱暖墨底 / 松烟青瓷墨松底 / 黛夜鎏金黛夜底 /
        // 暮山紫暮夜底
        QCOMPARE(calendarThemeTokens(QStringLiteral("paper"), true).panelTint,
                 QColor(0x1D, 0x1A, 0x15));
        QCOMPARE(calendarThemeTokens(QStringLiteral("pine"), true).panelTint,
                 QColor(0x17, 0x1D, 0x1A));
        QCOMPARE(calendarThemeTokens(QStringLiteral("gilt"), true).panelTint,
                 QColor(0x0F, 0x14, 0x1C));
        QCOMPARE(calendarThemeTokens(QStringLiteral("dusk"), true).panelTint,
                 QColor(0x16, 0x13, 0x20));
        // 明暗两套确实不同（同方向底板色不同）
        QVERIFY(calendarThemeTokens(QStringLiteral("paper"), false).panelTint
                != calendarThemeTokens(QStringLiteral("paper"), true).panelTint);
        // 新增字段齐全：周末列两色 + 待办三态互不相同且有效
        for (const QString &id : ids) {
            for (const bool dark : {false, true}) {
                const CalendarThemeTokens t = calendarThemeTokens(id, dark);
                QCOMPARE(t.id, id);
                QVERIFY(t.weekendDate.isValid());
                QVERIFY(t.weekendTint.isValid());
                QVERIFY(t.weekendTint.alpha() > 0 && t.weekendTint.alpha() < 64);
                QVERIFY(t.todoWaiting.isValid() && t.todoDone.isValid()
                        && t.todoOver.isValid());
                QVERIFY(t.todoWaiting != t.todoDone);
                QVERIFY(t.todoDone != t.todoOver);
                QVERIFY(t.todoWaiting != t.todoOver);
            }
            // 浅色套待办等待字必须深（浅玻璃上亮字不可读），深色套必须亮
            QVERIFY(calendarThemeTokens(id, false).todoWaiting.lightness() < 128);
            QVERIFY(calendarThemeTokens(id, true).todoWaiting.lightness() > 128);
        }
        // 未知 id 回退默认方向 paper；旧档 id（ink/cloud/sand/obsidian）同落
        QCOMPARE(calendarThemeTokens(QStringLiteral("whatever"), true).id,
                 QStringLiteral("paper"));
        QCOMPARE(calendarThemeTokens(QStringLiteral("ink"), true).id,
                 QStringLiteral("paper"));
        QCOMPARE(calendarThemeTokens(QStringLiteral("cloud"), false).id,
                 QStringLiteral("paper"));
        QCOMPARE(calendarThemeTokens(QStringLiteral("sand"), true).id,
                 QStringLiteral("paper"));
        QCOMPARE(calendarThemeTokens(QStringLiteral("obsidian"), true).id,
                 QStringLiteral("paper"));
        // pine 沿用：展示名已是松烟青瓷
        QCOMPARE(calendarThemeTitle(QStringLiteral("pine")),
                 QStringLiteral("松烟青瓷"));
    }
    void calendar_task_store_corrupt_file_bad_evidence()
    {
        // 数据目录重定向到临时目录，绝不写真实用户数据
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        // 文件缺失（首次使用）：正常空载，不留 .bad
        {
            const CalendarTaskStore first = CalendarTaskStore::load();
            QCOMPARE(first.all().size(), 0);
            QVERIFY(!QFileInfo::exists(CalendarSettings::tasksPath() + QStringLiteral(".bad")));
        }
        // 损坏档：load 返回空库 + .bad 留证（与 BoxCatalog 坏档自愈同法）
        {
            QFile bad(CalendarSettings::tasksPath());
            QVERIFY(bad.open(QIODevice::WriteOnly | QIODevice::Truncate));
            bad.write("{ broken json !!");
            bad.close();
            const CalendarTaskStore recovered = CalendarTaskStore::load();
            QCOMPARE(recovered.all().size(), 0);
            QVERIFY(QFileInfo::exists(CalendarSettings::tasksPath() + QStringLiteral(".bad")));
            // 留证后落盘自愈：新 save 走原子写，load 往返正常
            CalendarTaskStore store;
            store.set(QDate(2026, 11, 21), { { QStringLiteral("重建任务"), false, {} } });
            const CalendarTaskStore reloaded = CalendarTaskStore::load();
            QCOMPARE(reloaded.get(QDate(2026, 11, 21)).size(), 1);
            QCOMPARE(reloaded.get(QDate(2026, 11, 21)).at(0).text, QStringLiteral("重建任务"));
        }
        CalendarSettings::setDataDirOverride(QString());
    }

    void calendar_task_store_todo_fields_roundtrip()
    {
        // T-088：代办新字段（Id/Remind/Notified）往返；旧格式（无新键）读入
        // 得默认值，无损兼容
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        {
            CalendarTaskStore store;
            QVector<CalendarTaskItem> tasks;
            CalendarTaskItem a;
            a.text = QStringLiteral("带提醒的代办");
            a.time = QStringLiteral("09:30");
            a.id = QStringLiteral("abcd1234");
            a.remindMinutes = 30;
            a.notified = true;
            tasks.append(a);
            CalendarTaskItem b;
            b.text = QStringLiteral("三参聚合初始化兼容");
            tasks.append(b); // {text,done,time} 缺省项走默认成员初始化
            store.set(QDate(2026, 11, 30), tasks);
            const CalendarTaskStore back = CalendarTaskStore::load();
            const QVector<CalendarTaskItem> items = back.get(QDate(2026, 11, 30));
            QCOMPARE(items.size(), 2);
            QCOMPARE(items.at(0).id, QStringLiteral("abcd1234"));
            QCOMPARE(items.at(0).remindMinutes, 30);
            QCOMPARE(items.at(0).notified, true);
            QCOMPARE(items.at(1).id, QString());   // 未触碰条目 id 空（懒派发语义）
            QCOMPARE(items.at(1).remindMinutes, -1); // -1 = 跟随全局默认
            QCOMPARE(items.at(1).notified, false);
            // 导出串缺省新键不写出（旧版程序可读、体积不膨胀）：条目 a 显式
            // 非默认 → Remind/Notified 各出现一次且全属 a；条目 b 全默认 →
            // 不产出任何新键
            const QString json = back.exportJson();
            QCOMPARE(json.count(QStringLiteral("\"Remind\"")), 1);
            QCOMPARE(json.count(QStringLiteral("\"Notified\"")), 1);
            QVERIFY(json.contains(QStringLiteral("\"abcd1234\"")));
        }
        CalendarSettings::setDataDirOverride(QString());
    }

    // 批5：待办 id 生成由 8 位 hex 扩到 16 位 hex（64 位碰撞域，对齐移动端
    // 8 字节口径）。只改生成、不改解析——旧 8 位 id 存量条目照常定位可用
    void calendar_task_id_width_16hex()
    {
        const QString id = CalendarTaskItem::makeId();
        QCOMPARE(id.size(), 16);
        for (const QChar c : id)
            QVERIFY2((c >= QLatin1Char('0') && c <= QLatin1Char('9'))
                         || (c >= QLatin1Char('a') && c <= QLatin1Char('f')),
                     qUtf8Printable(QStringLiteral("id 非小写 hex：%1").arg(id)));
        QVERIFY2(CalendarTaskItem::makeId() != id, "连续两次生成不应相同");

        // 新旧 id 同表共存：locateTodo 按 id 全等匹配、不校验长度
        QVector<CalendarTaskItem> items(2);
        items[0].text = QStringLiteral("旧 8 位 id 条目");
        items[0].id = QStringLiteral("abcd1234");
        items[1].text = QStringLiteral("新 16 位 id 条目");
        items[1].id = QStringLiteral("0123456789abcdef");
        QCOMPARE(locateTodo(items, QStringLiteral("abcd1234"), QString()), 0);
        QCOMPARE(locateTodo(items, QStringLiteral("0123456789abcdef"), QString()), 1);
        QCOMPARE(locateTodo(items, QStringLiteral("deadbeefdeadbeef"), QString()), -1);
        QCOMPARE(locateTodo(items, QString(), QStringLiteral("新 16 位")), 1);
    }

    void calendar_task_store_card_fields_roundtrip()
    {
        // T-095：卡片双字段（Title/Desc）往返 + 展示回退（title 空回退 text）
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        {
            CalendarTaskStore store;
            QVector<CalendarTaskItem> tasks;
            CalendarTaskItem a;
            a.text = QStringLiteral("写周报");
            a.title = QStringLiteral("写周报");
            a.description = QStringLiteral("把本周进展汇总成三段，重点写阻塞项");
            tasks.append(a);
            CalendarTaskItem legacy;
            legacy.text = QStringLiteral("旧档条目"); // 无 title/desc（纯旧档）
            tasks.append(legacy);
            store.set(QDate(2026, 12, 1), tasks);
            const CalendarTaskStore back = CalendarTaskStore::load();
            const QVector<CalendarTaskItem> items = back.get(QDate(2026, 12, 1));
            QCOMPARE(items.size(), 2);
            QCOMPARE(items.at(0).title, QStringLiteral("写周报"));
            QVERIFY(items.at(0).description.contains(QStringLiteral("阻塞项")));
            QCOMPARE(items.at(0).displayTitle(), QStringLiteral("写周报"));
            // 展示回退：旧档 title 空 → displayTitle() = text（唯一口径）
            QCOMPARE(items.at(1).title, QString());
            QCOMPARE(items.at(1).description, QString());
            QCOMPARE(items.at(1).displayTitle(), QStringLiteral("旧档条目"));
            // 缺省键不写出：仅条目 a 产出 Title/Desc 各一次（体积不膨胀）
            const QString json = back.exportJson();
            QCOMPARE(json.count(QStringLiteral("\"Title\"")), 1);
            QCOMPARE(json.count(QStringLiteral("\"Desc\"")), 1);
        }
        // 手写旧格式（无 Title/Desc 键）读入得默认值
        {
            CalendarTaskStore store;
            QVERIFY(store.fromJson(QStringLiteral(
                "{\"2026-11-30\":[{\"Text\":\"纯文本旧档\",\"Done\":false}]}")));
            const QVector<CalendarTaskItem> items = store.get(QDate(2026, 11, 30));
            QCOMPARE(items.size(), 1);
            QCOMPARE(items.at(0).title, QString());
            QCOMPARE(items.at(0).description, QString());
            QCOMPARE(items.at(0).displayTitle(), QStringLiteral("纯文本旧档"));
        }
        CalendarSettings::setDataDirOverride(QString());
    }

    void todo_scheduler_due_rules()
    {
        // 纯函数零磁盘：fromJson 构造样本库（不触真实用户数据），逐条规则校验
        CalendarTaskStore store;
        QVERIFY(store.fromJson(QStringLiteral(
            "{\"2026-11-30\":["
            "{\"Text\":\"基准到期\",\"Done\":false,\"Time\":\"10:00\"},"
            "{\"Text\":\"已完成\",\"Done\":true,\"Time\":\"10:00\"},"
            "{\"Text\":\"已提醒\",\"Done\":false,\"Time\":\"10:00\",\"Notified\":true},"
            "{\"Text\":\"全天无时间\",\"Done\":false},"
            "{\"Text\":\"显式静音\",\"Done\":false,\"Time\":\"10:00\",\"Remind\":0},"
            "{\"Text\":\"覆盖全局\",\"Done\":false,\"Time\":\"18:00\",\"Remind\":30},"
            "{\"Text\":\"坏时间串\",\"Done\":false,\"Time\":\"25:99\"}"
            "]}")));
        const auto dueAt = [&](int h, int m, int globalLead) {
            return TodoScheduler::dueTodos(store, QDateTime(QDate(2026, 11, 30), QTime(h, m)),
                                           globalLead);
        };
        // 09:44 未到提前点（10:00 - 15min = 09:45）
        QVERIFY(dueAt(9, 44, 15).isEmpty());
        // 09:50：仅基准条目到期（18:00 覆盖条目未到 17:30）；done/notified/
        // 无时间/静音/坏时间全部跳过
        {
            const QVector<TodoDue> due = dueAt(9, 50, 15);
            QCOMPARE(due.size(), 1);
            QCOMPARE(due.at(0).index, 0);
            QCOMPARE(due.at(0).remindMinutes, 15);
            QCOMPARE(due.at(0).time, QTime(10, 0));
        }
        // 17:46：覆盖条目（提前 30）与基准条目双双到期
        {
            const QVector<TodoDue> due = dueAt(17, 46, 15);
            QCOMPARE(due.size(), 2);
            const TodoDue override1 = due.at(0).remindMinutes == 30 ? due.at(0) : due.at(1);
            QCOMPARE(override1.remindMinutes, 30); // 条目级覆盖压过全局 15
        }
        // 全局关闸（0）：显式覆盖条目仍提醒，跟随全局的条目静默
        {
            const QVector<TodoDue> due = dueAt(17, 46, 0);
            QCOMPARE(due.size(), 1);
            QCOMPARE(due.at(0).remindMinutes, 30);
        }
        // 宽限窗（12h）：23:46 时基准条目提醒点已过 14h（超宽限不补弹），
        // 覆盖条目提醒点 17:30 过 6h16m（仍在宽限内，补弹）
        {
            const QVector<TodoDue> due = dueAt(23, 46, 15);
            QCOMPARE(due.size(), 1);
            QCOMPARE(due.at(0).remindMinutes, 30);
        }
        // 有效提前量折叠：负值=跟随全局、0=关、上限钳 720
        {
            CalendarTaskItem it;
            it.remindMinutes = 99999;
            QCOMPARE(TodoScheduler::effectiveLead(it, 15), int(TodoScheduler::kMaxLeadMinutes));
            it.remindMinutes = -7;
            QCOMPARE(TodoScheduler::effectiveLead(it, 15), 15);
            QCOMPARE(TodoScheduler::effectiveLead(it, 0), 0);
            it.remindMinutes = 0;
            QCOMPARE(TodoScheduler::effectiveLead(it, 15), 0); // 显式 0 压过全局
        }
    }
    void mcp_todo_scheduler_ai_invisible()
    {
        // ai 滤网在调度层面的口径（T-122 遗产，服务旧档 ai=true 条目）：
        // TodoScheduler 不对 ai 条目产生提醒。T-138 起 CLI 直写不再打 ai
        // 标记（AI 写的=用户可见），本用例以手工构造 ai 条目守住滤网语义。
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        {
            CalendarTaskStore store;
            CalendarTaskItem human;
            human.text = QStringLiteral("人工待办");
            human.time = QStringLiteral("09:00");
            CalendarTaskItem ai;
            ai.text = QStringLiteral("AI 待办");
            ai.time = QStringLiteral("09:00");
            ai.ai = true;
            const QDate d = QDate::currentDate();
            store.set(d, {human, ai});
            const QDateTime now(d, QTime(9, 0, 30)); // 两件的默认提醒均已到点
            const QVector<TodoDue> due =
                TodoScheduler::dueTodos(store, now, 15);
            QCOMPARE(due.size(), 1); // 只剩人工条目（ai 不弹提醒）
            QCOMPARE(due.at(0).text, QStringLiteral("人工待办"));
        }
        CalendarSettings::setDataDirOverride(QString());
    }

    void calendarVisibleFilter()
    {
        // 批4：ai 过滤单一出口——isVisibleItem 谓词版（循环形态）与
        // visibleItems 容器版（拷贝滤除形态）：ai 条目滤除、普通条目保留、
        // 空集安全
        CalendarTaskItem human;
        human.text = QStringLiteral("人工待办");
        human.id = QStringLiteral("hum00001");
        CalendarTaskItem ai;
        ai.text = QStringLiteral("AI 待办");
        ai.id = QStringLiteral("ai000001");
        ai.ai = true;
        // 谓词版：ai 不可见、普通可见
        QVERIFY(!isVisibleItem(ai));
        QVERIFY(isVisibleItem(human));
        // 容器版：滤除 ai、保留普通
        const QVector<CalendarTaskItem> vis = visibleItems({human, ai});
        QCOMPARE(vis.size(), 1);
        QCOMPARE(vis.at(0).id, QStringLiteral("hum00001"));
        // 边界：空集与纯 ai 集 → 空集
        QVERIFY(visibleItems({}).isEmpty());
        QVERIFY(visibleItems({ai}).isEmpty());
    }

    void calendarVisibleRowMapping()
    {
        // 回归（2026-12-21 过期待办「MEAS跑代码」无法勾选）：面板 m_items 过滤
        // ai 后行号与 store 全量下标错位——ai 插在前方时按行号直写会改到隐藏
        // 条目。visibleRowToStoreIndex 换算：跳过 ai、越界 -1
        auto mk = [](const QString &text, bool ai = false) {
            CalendarTaskItem t;
            t.text = text;
            t.id = text;
            t.ai = ai;
            return t;
        };
        QVector<CalendarTaskItem> items{mk(QStringLiteral("开题")),
                                        mk(QStringLiteral("开题答辩"), true),
                                        mk(QStringLiteral("Meas跑代码"))};
        QCOMPARE(visibleRowToStoreIndex(items, 0), 0);
        QCOMPARE(visibleRowToStoreIndex(items, 1), 2); // 可见第 2 行 = 全量下标 2
        QCOMPARE(visibleRowToStoreIndex(items, 2), -1);
        QCOMPARE(visibleRowToStoreIndex(items, -1), -1);
        // 按换算下标勾选可见行 1：改到「Meas跑代码」，ai 条目保持未动
        const int at = visibleRowToStoreIndex(items, 1);
        items[at].done = true;
        QVERIFY(items.at(2).done);
        QVERIFY(!items.at(1).done);

        // 重排按可见口径：ai 条目相对位置不变，可见条目落位正确
        QVector<CalendarTaskItem> seq{mk(QStringLiteral("A")),
                                      mk(QStringLiteral("X"), true),
                                      mk(QStringLiteral("B")),
                                      mk(QStringLiteral("Y"), true),
                                      mk(QStringLiteral("C"))};
        reorderVisibleRow(seq, 0, 2); // 可见 [A,B,C] → [B,C,A]
        QCOMPARE(seq.at(0).text, QStringLiteral("X"));
        QCOMPARE(seq.at(1).text, QStringLiteral("B"));
        QCOMPARE(seq.at(2).text, QStringLiteral("Y"));
        QCOMPARE(seq.at(3).text, QStringLiteral("C"));
        QCOMPARE(seq.at(4).text, QStringLiteral("A"));
        reorderVisibleRow(seq, 2, 0); // 可见 [B,C,A] → [A,B,C]
        QStringList visibleOrder;
        for (const CalendarTaskItem &t : visibleItems(seq))
            visibleOrder << t.text;
        QCOMPARE(visibleOrder, QStringList({QStringLiteral("A"), QStringLiteral("B"),
                                            QStringLiteral("C")}));
        QCOMPARE(seq.at(0).text, QStringLiteral("X")); // ai 仍卡原位
        QCOMPARE(seq.at(2).text, QStringLiteral("B"));
        QCOMPARE(seq.at(3).text, QStringLiteral("Y"));
    }

    void calendarExportImportAi()
    {
        // 批4 导出/导入 ai 口径闭合：导出档=用户文件不含 ai 条目；导入档
        // Ai=true 导入后剥离（用户导入条目=用户可见）。盘上 tasks.json 与
        // load() 不受影响（save 全量、fromJson 保 ai 标记——mcp_domain_todo_
        // tools 既有断言锁定）
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        CalendarTaskStore store;
        CalendarTaskItem human;
        human.text = QStringLiteral("人工待办");
        human.id = QStringLiteral("hum00001");
        CalendarTaskItem ai;
        ai.text = QStringLiteral("AI 待办");
        ai.id = QStringLiteral("ai000001");
        ai.ai = true;
        const QDate d(2026, 12, 4);
        store.set(d, {human, ai});
        // 导出不含 ai 条目（正文与 Ai 键都不出现）
        const QString exported = store.exportJson();
        QVERIFY(!exported.contains(QStringLiteral("AI 待办")));
        QVERIFY(!exported.contains(QStringLiteral("Ai")));
        QVERIFY(exported.contains(QStringLiteral("人工待办")));
        // 盘上档仍全量（save 口径不变：ai 条目在档）
        const CalendarTaskStore disk = CalendarTaskStore::load();
        QCOMPARE(disk.get(d).size(), 2);
        QVERIFY(disk.get(d).at(1).ai);
        // 导入档含 Ai=true → 导入后条目在档且 ai=false
        CalendarTaskStore imported;
        QVERIFY(imported.importJson(QStringLiteral(
            "{\"2026-12-05\":[{\"Text\":\"外来待办\",\"Done\":false,\"Ai\":true}]}")));
        QCOMPARE(imported.get(QDate(2026, 12, 5)).size(), 1);
        QVERIFY(!imported.get(QDate(2026, 12, 5)).at(0).ai);
        QCOMPARE(imported.get(QDate(2026, 12, 5)).at(0).text,
                 QStringLiteral("外来待办"));
        // 坏档导入仍返回 false（importJson 复用 fromJson 解析口径）
        CalendarTaskStore bad;
        QVERIFY(!bad.importJson(QStringLiteral("not-json")));
        CalendarSettings::setDataDirOverride(QString());
    }
    void calendar_settings_roundtrip()
    {
        CalendarSettings s;
        QCOMPARE(s.x, 640);
        QCOMPARE(s.y, 20);
        QCOMPARE(s.width, 1260);
        QCOMPARE(s.height, 795);
        QCOMPARE(s.glassEffect, true);
        QCOMPARE(s.fontScale, 100);
        s.x = 100;
        s.y = 200;
        s.width = 800;
        s.height = 600;
        s.hidden = true;
        s.showLunar = false;
        s.showWeekNumbers = false;
        s.showEvents = false;
        s.glassEffect = false;
        s.fontScale = 135;
        s.showGuide = false;
        s.showNextMonthPill = false;
        s.remindLeadMinutes = 30; // T-088：代办提醒全局默认提前量
        const QJsonObject o = s.toJson();
        CalendarSettings back;
        back.fromJson(o);
        QCOMPARE(back.x, 100);
        QCOMPARE(back.y, 200);
        QCOMPARE(back.width, 800);
        QCOMPARE(back.height, 600);
        QCOMPARE(back.hidden, true);
        QCOMPARE(back.showLunar, false);
        QCOMPARE(back.fontScale, 135);
        QCOMPARE(back.remindLeadMinutes, 30);
        QCOMPARE(back.rect(), QRect(100, 200, 800, 600));
    }
    // 守护 dueTodos 输入顺序稳定：同日两条提醒时间相同的代办按 JSONL 顺序
    // 返回；提前量恰等于上限 720 分钟时照常生效（提醒点恰等于 now 仍到期）
    void todo_scheduler_due_order_stable()
    {
        CalendarTaskStore store;
        QVERIFY(store.fromJson(QStringLiteral(
            "{\"2026-11-30\":["
            "{\"Text\":\"第一条\",\"Done\":false,\"Time\":\"10:00\"},"
            "{\"Text\":\"第二条\",\"Done\":false,\"Time\":\"10:00\"},"
            "{\"Text\":\"满提前量\",\"Done\":false,\"Time\":\"22:00\",\"Remind\":720}"
            "]}")));
        // now=10:00：前两条同时到期（提前 15 分钟）；第三条提醒点 22:00-720min
        // 恰为 10:00（宽限 12h 边界含，实现口径：secsTo(now) <= 12h 即提醒）
        const QVector<TodoDue> due = TodoScheduler::dueTodos(
            store, QDateTime(QDate(2026, 11, 30), QTime(10, 0)), 15);
        QCOMPARE(due.size(), qsizetype(3));
        // 同日多条保持 JSONL 顺序（同日内按下标顺序遍历）
        QCOMPARE(due.at(0).index, 0);
        QCOMPARE(due.at(0).text, QStringLiteral("第一条"));
        QCOMPARE(due.at(1).index, 1);
        QCOMPARE(due.at(1).text, QStringLiteral("第二条"));
        QCOMPARE(due.at(0).remindAt, due.at(1).remindAt); // 提醒时间相同
        QCOMPARE(due.at(2).index, 2);
        // 提前量恰等于上限：720 生效，remindAt 恰等于 now（到期边界含）
        QCOMPARE(due.at(2).remindMinutes, int(TodoScheduler::kMaxLeadMinutes));
        QCOMPARE(due.at(2).remindAt, QDateTime(QDate(2026, 11, 30), QTime(10, 0)));
    }

    // 守护日历主题 token 表完整性：每个注册 id × 明暗两套的全部颜色 token
    // 非空合法、id/标题自洽；无效 id（含旧档 id）回退 paper（2026-12-10
    // 四方向制，旧档手改 JSON 的兜底口径不变）
    void calendar_theme_tokens_complete()
    {
        // 全部颜色 token 成员指针表：逐成员 isValid 守住「非空且合法」
        const QList<QColor CalendarThemeTokens::*> colors = {
            &CalendarThemeTokens::panelTint,      &CalendarThemeTokens::panelSolid,
            &CalendarThemeTokens::textPrimary,    &CalendarThemeTokens::textSecondary,
            &CalendarThemeTokens::textWeekHeader, &CalendarThemeTokens::solarTerm,
            &CalendarThemeTokens::link,           &CalendarThemeTokens::linkHover,
            &CalendarThemeTokens::accentWarm,     &CalendarThemeTokens::accentBar,
            &CalendarThemeTokens::weekendDate,    &CalendarThemeTokens::weekendTint,
            &CalendarThemeTokens::gridLine,       &CalendarThemeTokens::pillBg,
            &CalendarThemeTokens::pillBorder,     &CalendarThemeTokens::pillText,
            &CalendarThemeTokens::todoWaiting,    &CalendarThemeTokens::todoDone,
            &CalendarThemeTokens::todoOver,
        };
        const QStringList ids = calendarThemeIds();
        QCOMPARE(ids.size(), 4); // paper / pine / gilt / dusk
        for (const QString &id : ids) {
            for (const bool dark : {false, true}) {
                const CalendarThemeTokens t = calendarThemeTokens(id, dark);
                QCOMPARE(t.id, id); // id 自洽
                QVERIFY(!t.title.isEmpty());
                QCOMPARE(t.title, calendarThemeTitle(id));
                QVERIFY(t.panelTintBaseAlpha > 0);
                for (const auto color : colors)
                    QVERIFY2((t.*color).isValid(),
                             qPrintable(QStringLiteral("主题 %1（%2）存在无效颜色 token")
                                            .arg(id, dark ? QStringLiteral("深")
                                                          : QStringLiteral("浅"))));
            }
        }
        // 无效 id 回退默认方向 paper
        const CalendarThemeTokens fallback =
            calendarThemeTokens(QStringLiteral("no-such"), true);
        QCOMPARE(fallback.id, QStringLiteral("paper"));
    }
    // 守护 CalendarSettings 坏档自愈（与 calendar_task_store_corrupt_file_bad_evidence
    // 同法）：save 改走 QSaveFile 原子写后，settings.json 解析失败不再静默
    // 回默认——原档改名 .bad 留证后空载；后续 save 新档合法且不删旧证
    void calendar_settings_corrupt_file_bad_evidence()
    {
        // 数据目录重定向到临时目录，绝不写真实用户数据
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        // 正常 save：合法档可 load 往返，且无 .bad 残留
        {
            CalendarSettings s;
            s.x = 100;
            s.appearanceOpacity = 60;
            s.save();
            const CalendarSettings back = CalendarSettings::load();
            QCOMPARE(back.x, 100);
            QCOMPARE(back.appearanceOpacity, 60);
            QVERIFY(!QFileInfo::exists(CalendarSettings::settingsPath()
                                       + QStringLiteral(".bad")));
        }
        // 覆写成坏 JSON：load 返回默认值，.bad 留证且内容 = 坏档原文
        const QString badJson = QStringLiteral("{ broken");
        {
            QFile bad(CalendarSettings::settingsPath());
            QVERIFY(bad.open(QIODevice::WriteOnly | QIODevice::Truncate));
            bad.write(badJson.toUtf8());
            bad.close();
            const CalendarSettings recovered = CalendarSettings::load();
            QCOMPARE(recovered.x, 640); // 默认几何
            QCOMPARE(recovered.appearanceOpacity, 100); // 默认透明度
            QCOMPARE(recovered.appearanceTheme, QStringLiteral("paper")); // 默认主题
            const QString badPath =
                CalendarSettings::settingsPath() + QStringLiteral(".bad");
            QVERIFY(QFileInfo::exists(badPath));
            QFile evidence(badPath);
            QVERIFY(evidence.open(QIODevice::ReadOnly));
            QCOMPARE(QString::fromUtf8(evidence.readAll()), badJson);
        }
        // 留证后再 save：新档合法可 load，.bad 仍在（不删证）
        {
            CalendarSettings s;
            s.x = 200;
            s.save();
            const CalendarSettings back = CalendarSettings::load();
            QCOMPARE(back.x, 200);
            QVERIFY(QFileInfo::exists(CalendarSettings::settingsPath()
                                      + QStringLiteral(".bad")));
        }
        CalendarSettings::setDataDirOverride(QString());
    }
};

int runCalendarTests(int argc, char *argv[])
{
    CalendarTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_calendar.moc"
