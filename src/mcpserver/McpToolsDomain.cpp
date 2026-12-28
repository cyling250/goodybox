#include "McpTools.h"

#include "core/box/BoxCatalog.h"
#include "core/calendar/CalendarSettings.h"
#include "core/calendar/CalendarTheme.h" // calendarThemeIds：appearance_theme 合法值全集
#include "core/calendar/CalendarTaskStore.h"
#include "core/calendar/TodoProposal.h"  // T-122 提案制：改类工具不落盘，提案待桌面裁决
#include "core/calendar/TodoScheduler.h" // kMaxLeadMinutes 口径（clampRemindMinutes 注释）
#include "core/paths/Paths.h"
#include "core/search/SearchQuery.h"
#include "core/search/SnapshotSearcher.h"
#include "core/settings/Settings.h"
#include "core/translation/Translator.h"

#include <QDate>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QTime>
#include <QTimer>

#include <functional>
#include <map>
#include <memory>

namespace goodybox {

namespace {

QJsonObject err(const QString &message)
{
    return QJsonObject{{"ok", false}, {"error", message}};
}

// dirty 触碰（ExternalSyncWatcher 监听数据目录，读后即删协议）。
// T-147 修复：落点改 Paths::dirtyRoot()（双进程共享的单层 env 固定根）——
// 原 dataRoot 在 CLI 进程走 QStandardPaths（无 applicationName 漂到独立
// 目录且目录不存在时 open 静默失败），dirty 标记从未送达桌面端
void touchDirty(const QString &dataRoot, const QString &name)
{
    Q_UNUSED(dataRoot);
    const QString root = Paths::dirtyRoot();
    QDir().mkpath(root);
    QFile f(root + QLatin1Char('/') + name);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(QByteArray::number(QDateTime::currentMSecsSinceEpoch()));
}

QJsonObject calendarSettingsJson(const CalendarSettings &cal)
{
    return QJsonObject{
        {"show_lunar", cal.showLunar},
        {"show_week_numbers", cal.showWeekNumbers},
        {"show_events", cal.showEvents},
        {"glass", cal.glassEffect},
        {"show_guide", cal.showGuide},
        {"show_list", !cal.hidden},
        {"font_scale", cal.fontScale},
        {"remind_lead_minutes", cal.remindLeadMinutes},
        // T-103 外观字段（设置页已支持，MCP 读写面补齐）
        {"appearance_theme", cal.appearanceTheme},
        {"appearance_opacity", cal.appearanceOpacity},
    };
}

// 代办条目 → 工具输出（id/remind/reminded 为 T-088 字段；title/desc 为
// T-095 卡片双字段，title 空 = 旧档回退 text 展示；id 空 = 旧档条目尚未被
// 触碰懒派发，AGENT 定点操作前可先跑一次 todo_list 拿新 id）
QJsonObject todoItemJson(const CalendarTaskItem &it)
{
    return QJsonObject{{"id", it.id},
                       {"text", it.text},
                       {"title", it.title},
                       {"desc", it.description},
                       {"time", it.time},
                       {"done", it.done},
                       {"remind_minutes", double(it.remindMinutes)},
                       {"reminded", it.notified},
                       {"ai", it.ai}}; // T-122：true=AI 生成（agent 自管口径；用户不可见）
}

// ---- T-138 直写制（改类工具共用）：语义经 applyTodoProposal 落 store
//（CalendarTaskStore::set 即时落盘）→ touch calendar.dirty 唤醒面板重载。
// 返回 true = 已受理（*out 已赋完整结果）----
bool applyTodoDirect(const QString &dataRoot, TodoProposal p,
                     McpToolResult *out)
{
    if (p.action == QLatin1String("add"))
        // 调用方预置则沿用（如 calendar_task_add 需把 id 回填进旧出参形态）；
        // 未预置才现生成——与 applyTodoProposal 的「id 空才派发」同口径
        p.id = p.id.isEmpty() ? CalendarTaskItem::makeId() : p.id;
    CalendarTaskStore store = CalendarTaskStore::load();
    QString note;
    if (!applyTodoProposal(store, p, &note)) {
        *out = McpToolResult{err(note.isEmpty() ? QStringLiteral("写入失败") : note), true};
        return false;
    }
    touchDirty(dataRoot, QStringLiteral("calendar.dirty")); // 唤醒桌面面板重载
    QJsonObject payload{{"ok", true},
                        {"applied", p.action},
                        {"note", note}};
    if (!p.reason.trimmed().isEmpty())
        payload.insert(QStringLiteral("reason"), p.reason.trimmed());
    if (p.action == QLatin1String("add"))
        payload.insert(QStringLiteral("id"), p.id);
    else
        payload.insert(QStringLiteral("target_id"), p.targetId);
    *out = McpToolResult{payload, false};
    return true;
}

// date 条目定位：转调 CalendarTaskStore.h 的 locateTodo 单一实现（批4 收口，
// 与 TodoProposal 直写语义同源防漂移）——id 非空精确匹配，否则 match 子串首条
int findTodoIndex(const QVector<CalendarTaskItem> &items, const QString &id, const QString &match)
{
    return locateTodo(items, id, match);
}

// HH:mm 校验（空串 = 全天代办合法；非空必须可解析）
bool isValidHhmm(const QString &s)
{
    return s.isEmpty() || QTime::fromString(s, QStringLiteral("HH:mm")).isValid();
}

// 提前量钳制：负值（含缺省 -1）= 跟随全局；上限取 TodoScheduler 同一常量
//（两处不可能口径漂移）
int clampRemindMinutes(int v)
{
    if (v < 0)
        return -1;
    return qMin(v, int(TodoScheduler::kMaxLeadMinutes));
}

// 日期范围解析（calendar_tasks_get 与 todo_list 共用）：缺省 from = 今天，
// 缺省 to = from + defaultSpanDays（两工具历史缺省跨度不同——旧 tasks_get
// 缺省当天，todo_list 缺省 7 天，故由调用方给跨度，语义各自保持原样）
bool parseDateRange(const QJsonObject &args, int defaultSpanDays, QDate *from,
                    QDate *to, QString *error)
{
    const QDate today = QDate::currentDate();
    const QString start = args.value(QStringLiteral("date_start")).toString();
    const QString end = args.value(QStringLiteral("date_end")).toString();
    *from = start.isEmpty()
                ? today
                : QDate::fromString(start, QStringLiteral("yyyy-MM-dd"));
    *to = end.isEmpty()
              ? from->addDays(defaultSpanDays)
              : QDate::fromString(end, QStringLiteral("yyyy-MM-dd"));
    if (!from->isValid() || !to->isValid() || *to < *from) {
        *error = QStringLiteral("日期非法或 end 早于 start");
        return false;
    }
    if (from->daysTo(*to) > 400)
        *to = from->addDays(400); // 单次范围上限（上下文纪律）
    return true;
}

// 逐日收集（范围通常数日～数月；CalendarTaskStore::all 无序，按日期升序输出）。
// 收口：原 calendar_tasks_get 的 tasksJsonForRange 与 todo_list 内联循环是两份
// 同构实现，现共用本函数；count 回填条目总数（todo_list 出参用，tasks_get 不传）
QJsonObject collectTodosByDay(const CalendarTaskStore &store, const QDate &from,
                              const QDate &to, bool includeDone,
                              int *count = nullptr)
{
    QJsonObject days;
    int shown = 0;
    for (QDate d = from; d <= to; d = d.addDays(1)) {
        const QVector<CalendarTaskItem> items = store.get(d);
        if (items.isEmpty())
            continue;
        QJsonArray arr;
        for (const CalendarTaskItem &it : items) {
            if (!includeDone && it.done)
                continue;
            arr.append(todoItemJson(it));
            ++shown;
        }
        if (!arr.isEmpty())
            days.insert(CalendarTaskStore::keyFor(d), arr);
    }
    if (count)
        *count = shown;
    return days;
}

// 日报/月报清单（上下文管理：AI 先查目录，再按需读单篇）
QJsonArray digestInventory(const QString &dshBaseDir)
{
    QJsonArray out;
    const auto addDir = [&out](const QDir &d, const QString &kind) {
        for (const QFileInfo &fi : d.entryInfoList({"*.md"}, QDir::Files, QDir::Name)) {
            QFile f(fi.absoluteFilePath());
            QString title;
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                title = QString::fromUtf8(f.readLine()).trimmed().left(80);
            }
            out.append(QJsonObject{{"kind", kind},
                                   {"name", fi.fileName()},
                                   {"path", fi.absoluteFilePath()},
                                   {"size", double(fi.size())},
                                   {"modified", fi.lastModified().toString(Qt::ISODate)},
                                   {"title", title}});
        }
    };
    addDir(QDir(dshBaseDir + QStringLiteral("/daily")), QStringLiteral("daily"));
    addDir(QDir(dshBaseDir + QStringLiteral("/monthly")), QStringLiteral("monthly"));
    return out;
}

// ============================================================
// 域工具注册表：descriptor（tools/list 载荷）与 handler 同表登记——
// 新增工具只追加一个条目，tools/list 与分发天然同源。原 domainToolDescriptors
// 与 runDomainTool if-else 链是两处独立清单，历史上失配出过 bug，收口为单表。
// ============================================================
struct DomainToolEntry
{
    // handler 统一签名：数据根 + 参数 + 结果出口；返回 true = 已受理（*out 已赋完整结果）
    using Handler = std::function<bool(const QString &dataRoot, const QJsonObject &args,
                                       McpToolResult *out)>;
    QString name;            // 查表键（= tools/list 的 name 字段）
    QString description;     // tools/list 描述
    QJsonObject inputSchema; // tools/list 输入 schema
    Handler handler;         // 实现（原 if 链各分支实现体，行为逐条一致）
    const char *module = nullptr; // T-120 拆分：模块归属（注册表构建末尾按名前缀派生）
};

// 函数级 static 惰性构建：description/schema 全为字面量（tools/list 输出与
// 原"每次调用现拼"逐字段一致）；Settings 等运行时状态一律在 handler 调用时
// 求值——与原实现的取值时机相同
const QVector<DomainToolEntry> &domainToolRegistry()
{
    static const QVector<DomainToolEntry> registry = [] {
        // schema 速记（原 domainToolDescriptors 局部 lambda 原样上提）
        const auto strProp = [](const QString &desc) {
            return QJsonObject{{"type", QStringLiteral("string")}, {"description", desc}};
        };
        const auto intProp = [](const QString &desc) {
            return QJsonObject{{"type", QStringLiteral("integer")}, {"description", desc}};
        };
        const auto boolProp = [](const QString &desc) {
            return QJsonObject{{"type", QStringLiteral("boolean")}, {"description", desc}};
        };
        const auto objectSchema = [](const QJsonObject &props) {
            return QJsonObject{{"type", QStringLiteral("object")}, {"properties", props}};
        };
        const auto makeTool = [](const QString &name, const QString &description,
                                 const QJsonObject &schema, DomainToolEntry::Handler handler) {
            DomainToolEntry e;
            e.name = name;
            e.description = description;
            e.inputSchema = schema;
            e.handler = std::move(handler);
            return e;
        };

        QVector<DomainToolEntry> reg;
        reg.reserve(29); // 24（T-138 CLI 面）+ 5（T-150 回补：activity_daily + digest 读写四件）

        // ---- 日历域 ----
        // 兼容入口说明（批5 收口）：tasks_get / task_add / task_delete 是
        // T-088 前的旧名，保留名与入参只为不打断既有 CLI 调用方；三者的
        // 读写**不再各自实现**——读走 collectTodosByDay/parseDateRange、
        // 改走 applyTodoDirect→applyTodoProposal（与 todo_* 同一条写盘管线）、
        // 定位走 locateTodo（findTodoIndex 转调）。新增日历能力请只改那三处
        // 单实现，不要在此另起一份循环或匹配逻辑。
        QJsonObject tasksGetProps;
        tasksGetProps.insert(QStringLiteral("date_start"), strProp(QStringLiteral("起始日期 YYYY-MM-DD，默认今天")));
        tasksGetProps.insert(QStringLiteral("date_end"), strProp(QStringLiteral("结束日期 YYYY-MM-DD，默认同 start")));
        reg.append(makeTool(
            QStringLiteral("goodybox_calendar_tasks_get"),
            QStringLiteral("读取桌面日历日程（按日期范围）。日程也用于回答「昨天有什么计划/接下来要做什么」。"),
            objectSchema(tasksGetProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                QDate from, to;
                QString why;
                if (!parseDateRange(args, 0, &from, &to, &why)) {
                    *out = McpToolResult{err(why), true};
                    return true;
                }
                // 出参口径不变（ok/from/to/days）；收集与 todo_list 共用单实现
                *out = {QJsonObject{{"ok", true},
                                    {"from", from.toString(QStringLiteral("yyyy-MM-dd"))},
                                    {"to", to.toString(QStringLiteral("yyyy-MM-dd"))},
                                    {"days", collectTodosByDay(
                                                 CalendarTaskStore::load(), from, to, true)}},
                        false};
                return true;
            }));
        QJsonObject taskAddProps;
        taskAddProps.insert(QStringLiteral("date"), strProp(QStringLiteral("日期 YYYY-MM-DD")));
        taskAddProps.insert(QStringLiteral("text"), strProp(QStringLiteral("日程内容")));
        taskAddProps.insert(QStringLiteral("time"), strProp(QStringLiteral("可选 HH:mm 时间前缀")));
        reg.append(makeTool(
            QStringLiteral("goodybox_calendar_task_add"),
            QStringLiteral("新增一条日程（写入桌面日历，立即生效）。替用户记日程/安排计划时用。"),
            objectSchema(taskAddProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QDate d = QDate::fromString(args.value(QStringLiteral("date")).toString(),
                                                  QStringLiteral("yyyy-MM-dd"));
                const QString text = args.value(QStringLiteral("text")).toString().trimmed();
                if (!d.isValid() || text.isEmpty()) {
                    *out = McpToolResult{err(QStringLiteral("date/text 必填且日期格式 YYYY-MM-DD")), true};
                    return true;
                }
                const QString time = args.value(QStringLiteral("time")).toString();
                if (!isValidHhmm(time)) {
                    *out = McpToolResult{err(QStringLiteral("time 格式应为 HH:mm")), true};
                    return true;
                }
                // 收口：旧写法直接 append + store.set，是 todo_add 之外的第二条
                // 写盘实现（且不写 title/desc/remind，产物 title 恒空）。改走
                // applyTodoProposal 直写管线（T-138 单一语义源）——本工具只有
                // text 一个正文参数，故 title/text 同值写入（T-095 口径）
                TodoProposal p;
                p.action = QStringLiteral("add");
                p.date = d;
                p.title = text;
                p.text = text;
                p.time = time;
                p.id = CalendarTaskItem::makeId(); // 预置：出参要回填旧口径 id
                if (!applyTodoDirect(dataRoot, p, out))
                    return true;
                // 出参沿用本工具旧口径（ok/id/note）；applied 等新字段不外泄
                *out = {QJsonObject{{"ok", true},
                                    {"id", p.id},
                                    {"note", QStringLiteral("日程已写入桌面日历 %1").arg(d.toString(QStringLiteral("yyyy-MM-dd")))}},
                        false};
                return true;
            }));
        QJsonObject taskDelProps;
        taskDelProps.insert(QStringLiteral("date"), strProp(QStringLiteral("日期 YYYY-MM-DD")));
        taskDelProps.insert(QStringLiteral("match"), strProp(QStringLiteral("日程文本子串（删除第一条匹配）")));
        reg.append(makeTool(
            QStringLiteral("goodybox_calendar_task_delete"),
            QStringLiteral("删除一条日程（按文本子串匹配第一条）。"),
            objectSchema(taskDelProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QDate d = QDate::fromString(args.value(QStringLiteral("date")).toString(),
                                                  QStringLiteral("yyyy-MM-dd"));
                const QString match = args.value(QStringLiteral("match")).toString().trimmed();
                if (!d.isValid() || match.isEmpty()) {
                    *out = McpToolResult{err(QStringLiteral("date/match 必填")), true};
                    return true;
                }
                // 收口：定位转调 locateTodo 单一实现（原内联子串循环是第二份
                // 匹配逻辑，与 todo_delete 口径漂移风险源）；删除同样委托提案
                // 管线，不再自己改表写盘
                const QVector<CalendarTaskItem> items =
                    CalendarTaskStore::load().get(d);
                const int at = findTodoIndex(items, QString(), match);
                if (at < 0) {
                    *out = McpToolResult{err(QStringLiteral("该日期没有匹配的日程")), true};
                    return true;
                }
                TodoProposal p;
                p.action = QStringLiteral("delete");
                p.date = d;
                p.targetId = items.at(at).id;
                p.targetMatch = match;
                p.beforeTitle = items.at(at).displayTitle();
                p.beforeText = items.at(at).text;
                p.beforeDone = items.at(at).done;
                if (!applyTodoDirect(dataRoot, p, out))
                    return true;
                // 出参沿用本工具旧口径（ok/note）
                *out = {QJsonObject{{"ok", true}, {"note", QStringLiteral("已删除日程：%1").arg(match)}},
                        false};
                return true;
            }));
        reg.append(makeTool(
            QStringLiteral("goodybox_calendar_settings_get"),
            QStringLiteral("读取桌面日历显示设置（农历/周数/日程/毛玻璃/字体缩放等）。"),
            objectSchema(QJsonObject{}),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                *out = {QJsonObject{{"ok", true},
                                    {"settings", calendarSettingsJson(CalendarSettings::load())}},
                        false};
                return true;
            }));
        QJsonObject calSetProps;
        calSetProps.insert(QStringLiteral("show_lunar"), boolProp(QStringLiteral("显示农历/节气/节日")));
        calSetProps.insert(QStringLiteral("show_week_numbers"), boolProp(QStringLiteral("显示周数")));
        calSetProps.insert(QStringLiteral("show_events"), boolProp(QStringLiteral("显示日程内容")));
        calSetProps.insert(QStringLiteral("glass"), boolProp(QStringLiteral("毛玻璃特效")));
        calSetProps.insert(QStringLiteral("font_scale"), intProp(QStringLiteral("字体缩放 70~160（%）")));
        calSetProps.insert(QStringLiteral("show_list"), boolProp(QStringLiteral("显示日历清单（false=从桌面隐藏）")));
        calSetProps.insert(QStringLiteral("remind_lead_minutes"), intProp(QStringLiteral("代办提醒全局默认提前量（分钟，0=不提醒，上限 720）")));
        // 合法值写死 calendarThemeIds() 全集（ink/pine/cloud/sand；obsidian
        // 为旧档别名不收新值，与设置页下拉一致）
        calSetProps.insert(QStringLiteral("appearance_theme"), strProp(QStringLiteral("配色方向 id：paper/pine/gilt/dusk")));
        calSetProps.insert(QStringLiteral("appearance_opacity"), intProp(QStringLiteral("底板不透明度 20–100（%）")));
        reg.append(makeTool(
            QStringLiteral("goodybox_calendar_settings_set"),
            QStringLiteral("修改桌面日历显示设置（只传要改的字段，立即生效）。"
                           "用户说「把日历的农历关掉」这类需求时用。"),
            objectSchema(calSetProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                CalendarSettings cal = CalendarSettings::load();
                if (args.contains(QStringLiteral("show_lunar")))
                    cal.showLunar = args.value(QStringLiteral("show_lunar")).toBool();
                if (args.contains(QStringLiteral("show_week_numbers")))
                    cal.showWeekNumbers = args.value(QStringLiteral("show_week_numbers")).toBool();
                if (args.contains(QStringLiteral("show_events")))
                    cal.showEvents = args.value(QStringLiteral("show_events")).toBool();
                if (args.contains(QStringLiteral("glass")))
                    cal.glassEffect = args.value(QStringLiteral("glass")).toBool();
                if (args.contains(QStringLiteral("show_guide")))
                    cal.showGuide = args.value(QStringLiteral("show_guide")).toBool();
                if (args.contains(QStringLiteral("show_list")))
                    cal.hidden = !args.value(QStringLiteral("show_list")).toBool();
                if (args.contains(QStringLiteral("font_scale"))) {
                    const int scale = args.value(QStringLiteral("font_scale")).toInt(100);
                    cal.fontScale = qBound(70, scale, 160);
                }
                if (args.contains(QStringLiteral("remind_lead_minutes"))) {
                    const int lead = args.value(QStringLiteral("remind_lead_minutes")).toInt(15);
                    cal.remindLeadMinutes =
                        qBound(0, lead, int(TodoScheduler::kMaxLeadMinutes));
                }
                // 非空 = 传了非法主题（记原值供 note 说明），整段忽略不改主题
                QString invalidTheme;
                if (args.contains(QStringLiteral("appearance_theme"))) {
                    const QString theme =
                        args.value(QStringLiteral("appearance_theme")).toString();
                    // 仅 calendarThemeIds() 全集内的 id 才落（未知 id 会让
                    // 渲染端静默回退 ink，与用户意图不符，不如显式忽略）
                    if (calendarThemeIds().contains(theme))
                        cal.appearanceTheme = theme;
                    else
                        invalidTheme = theme;
                }
                if (args.contains(QStringLiteral("appearance_opacity")))
                    // 与 CalendarSettings::fromJson 同口径：20–100 钳制
                    cal.appearanceOpacity =
                        qBound(20, args.value(QStringLiteral("appearance_opacity")).toInt(100), 100);
                cal.save();
                touchDirty(dataRoot, QStringLiteral("calendar.dirty"));
                *out = {QJsonObject{{"ok", true},
                                    {"settings", calendarSettingsJson(cal)},
                                    {"note", invalidTheme.isEmpty()
                                                 ? QStringLiteral("桌面日历设置已生效")
                                                 : QStringLiteral("桌面日历设置已生效"
                                                                  "（appearance_theme 无效已忽略：%1）")
                                                       .arg(invalidTheme)}},
                        false};
                return true;
            }));

        // ---- 代办域（T-088，2026-11-30：日历日程升级为代办——完成态/时间/
        // 提前提醒；写 tasks.json + calendar.dirty，宿主 ≤30s 重扫提醒） ----
        QJsonObject todoListProps;
        todoListProps.insert(QStringLiteral("date_start"), strProp(QStringLiteral("起始日期 YYYY-MM-DD，默认今天")));
        todoListProps.insert(QStringLiteral("date_end"), strProp(QStringLiteral("结束日期 YYYY-MM-DD，默认 start+7 天")));
        todoListProps.insert(QStringLiteral("include_done"), boolProp(QStringLiteral("是否包含已完成条目（默认 true）")));
        reg.append(makeTool(
            QStringLiteral("goodybox_todo_list"),
            QStringLiteral("读取代办清单（含 id/完成态/时间/提前提醒）。回答「今天/接下来有什么事」；"
                           "完成/删除/修改前先取条目 id。"),
            objectSchema(todoListProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                QDate from, to;
                QString why;
                if (!parseDateRange(args, 7, &from, &to, &why)) { // 缺省跨度 7 天
                    *out = McpToolResult{err(why), true};
                    return true;
                }
                const bool includeDone = args.contains(QStringLiteral("include_done"))
                                             ? args.value(QStringLiteral("include_done")).toBool()
                                             : true;
                CalendarTaskStore store = CalendarTaskStore::load();
                // 旧档条目懒派发 id（读写升级）：首次 list 后全库可定点操作；
                // 仅变更过的日期落盘（set 一次整文件写），再 touch dirty 让宿主
                // 内存库同步拿到 id
                bool migrated = false;
                const QList<QString> keys = store.all().keys();
                for (const QString &key : keys) {
                    const QDate d = QDate::fromString(key, QStringLiteral("yyyy-MM-dd"));
                    if (!d.isValid())
                        continue;
                    QVector<CalendarTaskItem> items = store.get(d);
                    bool dayChanged = false;
                    for (CalendarTaskItem &it : items) {
                        if (it.id.isEmpty()) {
                            it.id = CalendarTaskItem::makeId();
                            dayChanged = true;
                        }
                    }
                    if (dayChanged) {
                        store.set(d, items);
                        migrated = true;
                    }
                }
                if (migrated)
                    touchDirty(dataRoot, QStringLiteral("calendar.dirty"));
                int shown = 0;
                const QJsonObject days =
                    collectTodosByDay(store, from, to, includeDone, &shown);
                QJsonObject payload{{"ok", true},
                                    {"from", from.toString(QStringLiteral("yyyy-MM-dd"))},
                                    {"to", to.toString(QStringLiteral("yyyy-MM-dd"))},
                                    {"count", double(shown)},
                                    {"days", days}};
                if (migrated)
                    payload.insert(QStringLiteral("note"),
                                   QStringLiteral("旧数据条目已补发 id，后续可按 id 定点操作"));
                *out = McpToolResult{payload, false};
                return true;
            }));
        QJsonObject todoAddProps;
        todoAddProps.insert(QStringLiteral("date"), strProp(QStringLiteral("日期 YYYY-MM-DD")));
        todoAddProps.insert(QStringLiteral("title"), strProp(QStringLiteral("标题——严格 ≤10 个汉字（硬约束：桌面日历格子空间有限，超长先归纳压缩再写入）；细节放 desc 简介")));
        todoAddProps.insert(QStringLiteral("desc"), strProp(QStringLiteral("可选简介——细节/上下文放这里（任意长度，卡片展开可见）；标题只留要点")));
        todoAddProps.insert(QStringLiteral("text"), strProp(QStringLiteral("兼容参数：未传 title 时作为标题使用（≤10 个汉字）")));
        todoAddProps.insert(QStringLiteral("time"), strProp(QStringLiteral("可选 HH:mm；不带时间 = 全天代办（不参与提醒）")));
        todoAddProps.insert(QStringLiteral("remind_minutes"), intProp(QStringLiteral("可选 提前提醒分钟数：缺省=跟随全局；0=这条不提醒；上限 720")));
        reg.append(makeTool(
            QStringLiteral("goodybox_todo_add"),
            QStringLiteral("新增一条待办，直接写入并立即生效（T-138 直写制：日历面板实时刷新，"
                           "无弹窗裁决）。替用户记事/安排计划时用；标题严格 ≤10 个汉字，"
                           "细节放 desc。写入的待办用户直接可见。"),
            objectSchema(todoAddProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QDate d = QDate::fromString(args.value(QStringLiteral("date")).toString(),
                                                  QStringLiteral("yyyy-MM-dd"));
                const QString text = args.value(QStringLiteral("text")).toString().trimmed();
                const QString titleIn = args.value(QStringLiteral("title")).toString().trimmed();
                if (!d.isValid() || (titleIn.isEmpty() && text.isEmpty())) {
                    *out = McpToolResult{err(QStringLiteral("date 必填（格式 YYYY-MM-DD）；title/text 必填其一")), true};
                    return true;
                }
                const QString time = args.value(QStringLiteral("time")).toString();
                if (!isValidHhmm(time)) {
                    *out = McpToolResult{err(QStringLiteral("time 格式应为 HH:mm")), true};
                    return true;
                }
                // T-095：title 是展示主文本，text 与之同值写入（旧口径兼容）
                TodoProposal p;
                p.action = QStringLiteral("add");
                p.date = d;
                p.title = titleIn.isEmpty() ? text : titleIn;
                p.text = p.title;
                p.desc = args.value(QStringLiteral("desc")).toString().trimmed();
                p.time = time;
                if (args.contains(QStringLiteral("remind_minutes")))
                    p.remindMinutes = clampRemindMinutes(
                        args.value(QStringLiteral("remind_minutes")).toInt(-1));
                p.reason = args.value(QStringLiteral("reason")).toString();
                applyTodoDirect(dataRoot, p, out);
                return true;
            }));
        QJsonObject todoCompleteProps;
        todoCompleteProps.insert(QStringLiteral("date"), strProp(QStringLiteral("日期 YYYY-MM-DD")));
        todoCompleteProps.insert(QStringLiteral("id"), strProp(QStringLiteral("条目 id（todo_list 取）；与 match 二选一")));
        todoCompleteProps.insert(QStringLiteral("match"), strProp(QStringLiteral("文本子串（命中第一条）；id 优先")));
        todoCompleteProps.insert(QStringLiteral("done"), boolProp(QStringLiteral("true=标记完成（默认），false=取消完成")));
        reg.append(makeTool(
            QStringLiteral("goodybox_todo_complete"),
            QStringLiteral("标记待办完成/取消完成，直接写入并立即生效（T-138 直写制：日历面板"
                           "实时刷新，无弹窗裁决）。对照活动数据判断用户已做完某条待办时用；"
                           "判断依据写进你的回复里说明。"),
            objectSchema(todoCompleteProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QDate d = QDate::fromString(args.value(QStringLiteral("date")).toString(),
                                                  QStringLiteral("yyyy-MM-dd"));
                if (!d.isValid()) {
                    *out = McpToolResult{err(QStringLiteral("date 必填且格式 YYYY-MM-DD")), true};
                    return true;
                }
                const QString id = args.value(QStringLiteral("id")).toString();
                const QString match = args.value(QStringLiteral("match")).toString();
                if (id.isEmpty() && match.isEmpty()) {
                    *out = McpToolResult{err(QStringLiteral("id/match 必填其一")), true};
                    return true;
                }
                CalendarTaskStore store = CalendarTaskStore::load();
                QVector<CalendarTaskItem> items = store.get(d);
                const int at = findTodoIndex(items, id, match);
                if (at < 0) {
                    *out = McpToolResult{err(QStringLiteral("该日期没有匹配的代办")), true};
                    return true;
                }
                TodoProposal p;
                p.action = QStringLiteral("complete");
                p.date = d;
                p.targetId = items.at(at).id;
                p.targetMatch = match;
                p.done = !args.contains(QStringLiteral("done"))
                             ? true
                             : args.value(QStringLiteral("done")).toBool();
                p.beforeTitle = items.at(at).displayTitle();
                p.beforeText = items.at(at).text;
                p.beforeDone = items.at(at).done;
                p.reason = args.value(QStringLiteral("reason")).toString();
                applyTodoDirect(dataRoot, p, out);
                return true;
            }));
        QJsonObject todoDelProps;
        todoDelProps.insert(QStringLiteral("date"), strProp(QStringLiteral("日期 YYYY-MM-DD")));
        todoDelProps.insert(QStringLiteral("id"), strProp(QStringLiteral("条目 id（todo_list 取）；与 match 二选一")));
        todoDelProps.insert(QStringLiteral("match"), strProp(QStringLiteral("文本子串（删除第一条匹配）；id 优先")));
        reg.append(makeTool(
            QStringLiteral("goodybox_todo_delete"),
            QStringLiteral("删除一条待办，直接写入并立即生效（T-138 直写制）。仅限作废/错录"
                           "条目——用户自己的待办没有充分证据不要删；删除依据写进你的回复里"
                           "说明（先列将删条目再动手）。"),
            objectSchema(todoDelProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QDate d = QDate::fromString(args.value(QStringLiteral("date")).toString(),
                                                  QStringLiteral("yyyy-MM-dd"));
                if (!d.isValid()) {
                    *out = McpToolResult{err(QStringLiteral("date 必填且格式 YYYY-MM-DD")), true};
                    return true;
                }
                const QString id = args.value(QStringLiteral("id")).toString();
                const QString match = args.value(QStringLiteral("match")).toString();
                if (id.isEmpty() && match.isEmpty()) {
                    *out = McpToolResult{err(QStringLiteral("id/match 必填其一")), true};
                    return true;
                }
                CalendarTaskStore store = CalendarTaskStore::load();
                QVector<CalendarTaskItem> items = store.get(d);
                const int at = findTodoIndex(items, id, match);
                if (at < 0) {
                    *out = McpToolResult{err(QStringLiteral("该日期没有匹配的代办")), true};
                    return true;
                }
                TodoProposal p;
                p.action = QStringLiteral("delete");
                p.date = d;
                p.targetId = items.at(at).id;
                p.targetMatch = match;
                p.beforeTitle = items.at(at).displayTitle();
                p.beforeText = items.at(at).text;
                p.beforeDone = items.at(at).done;
                p.reason = args.value(QStringLiteral("reason")).toString();
                applyTodoDirect(dataRoot, p, out);
                return true;
            }));
        QJsonObject todoEditProps;
        todoEditProps.insert(QStringLiteral("date"), strProp(QStringLiteral("条目当前所在日期 YYYY-MM-DD")));
        todoEditProps.insert(QStringLiteral("id"), strProp(QStringLiteral("条目 id（todo_list 取）；与 match 二选一")));
        todoEditProps.insert(QStringLiteral("match"), strProp(QStringLiteral("文本子串（命中第一条）；id 优先")));
        todoEditProps.insert(QStringLiteral("title"), strProp(QStringLiteral("新标题（缺省不改；严格 ≤10 个汉字，超出先归纳压缩）")));
        todoEditProps.insert(QStringLiteral("desc"), strProp(QStringLiteral("新简介（缺省不改；任意长度，卡片展开可见；传空串=清除）")));
        todoEditProps.insert(QStringLiteral("text"), strProp(QStringLiteral("兼容参数：未传 title 时作为新标题使用")));
        todoEditProps.insert(QStringLiteral("time"), strProp(QStringLiteral("新时间 HH:mm（缺省不改；改时间会重置提醒状态）")));
        todoEditProps.insert(QStringLiteral("new_date"), strProp(QStringLiteral("新日期 YYYY-MM-DD——跨日改期用（T-138 新增）：条目整条移动到目标日期，保留原 id")));
        todoEditProps.insert(QStringLiteral("remind_minutes"), intProp(QStringLiteral("提前提醒分钟数：-1/缺省=跟随全局；0=不提醒；上限 720（改动会重置提醒状态）")));
        todoEditProps.insert(QStringLiteral("reset_reminder"), boolProp(QStringLiteral("true=重置提醒状态为未提醒（默认 false）")));
        reg.append(makeTool(
            QStringLiteral("goodybox_todo_edit"),
            QStringLiteral("修改一条待办（标题/简介/时间/提前提醒/跨日改期），直接写入并立即生效"
                           "（T-138 直写制：日历面板实时刷新，无弹窗裁决）。只传要改的字段；"
                           "改期传 new_date（原 date 定位条目当前所在日期）。"),
            objectSchema(todoEditProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QDate d = QDate::fromString(args.value(QStringLiteral("date")).toString(),
                                                  QStringLiteral("yyyy-MM-dd"));
                if (!d.isValid()) {
                    *out = McpToolResult{err(QStringLiteral("date 必填且格式 YYYY-MM-DD")), true};
                    return true;
                }
                const QString id = args.value(QStringLiteral("id")).toString();
                const QString match = args.value(QStringLiteral("match")).toString();
                if (id.isEmpty() && match.isEmpty()) {
                    *out = McpToolResult{err(QStringLiteral("id/match 必填其一")), true};
                    return true;
                }
                // new_date 预校验（合法或未传；与定位日期同日等价于不改期）
                QDate newDate;
                if (args.contains(QStringLiteral("new_date"))) {
                    newDate = QDate::fromString(args.value(QStringLiteral("new_date")).toString(),
                                                QStringLiteral("yyyy-MM-dd"));
                    if (!newDate.isValid()) {
                        *out = McpToolResult{err(QStringLiteral("new_date 格式应为 YYYY-MM-DD")), true};
                        return true;
                    }
                }
                CalendarTaskStore store = CalendarTaskStore::load();
                QVector<CalendarTaskItem> items = store.get(d);
                const int at = findTodoIndex(items, id, match);
                if (at < 0) {
                    *out = McpToolResult{err(QStringLiteral("该日期没有匹配的代办")), true};
                    return true;
                }
                // title 缺省时 text 兜底（旧调用方不变）；空串校验在写入前完成
                QString newTitle;
                if (args.contains(QStringLiteral("title"))) {
                    newTitle = args.value(QStringLiteral("title")).toString().trimmed();
                    if (newTitle.isEmpty()) {
                        *out = McpToolResult{err(QStringLiteral("title 不能为空")), true};
                        return true;
                    }
                } else if (args.contains(QStringLiteral("text"))) {
                    newTitle = args.value(QStringLiteral("text")).toString().trimmed();
                    if (newTitle.isEmpty()) {
                        *out = McpToolResult{err(QStringLiteral("text 不能为空")), true};
                        return true;
                    }
                }
                if (args.contains(QStringLiteral("time"))) {
                    const QString time = args.value(QStringLiteral("time")).toString();
                    if (!isValidHhmm(time)) {
                        *out = McpToolResult{err(QStringLiteral("time 格式应为 HH:mm")), true};
                        return true;
                    }
                }
                TodoProposal p;
                p.action = QStringLiteral("edit");
                p.date = d;
                p.targetId = items.at(at).id;
                p.targetMatch = match;
                p.beforeTitle = items.at(at).displayTitle();
                p.beforeText = items.at(at).text;
                p.beforeDone = items.at(at).done;
                if (args.contains(QStringLiteral("title"))) {
                    p.hasTitle = true;
                    p.newTitle = args.value(QStringLiteral("title")).toString().trimmed();
                } else if (args.contains(QStringLiteral("text"))) {
                    p.hasTitle = true;
                    p.newTitle = args.value(QStringLiteral("text")).toString().trimmed();
                }
                if (args.contains(QStringLiteral("desc"))) {
                    p.hasDesc = true;
                    p.newDesc = args.value(QStringLiteral("desc")).toString().trimmed();
                }
                if (args.contains(QStringLiteral("time"))) {
                    p.hasTime = true;
                    p.newTime = args.value(QStringLiteral("time")).toString();
                }
                if (args.contains(QStringLiteral("remind_minutes"))) {
                    p.hasRemind = true;
                    p.newRemind = clampRemindMinutes(
                        args.value(QStringLiteral("remind_minutes")).toInt(-1));
                }
                p.hasResetReminder = args.value(QStringLiteral("reset_reminder")).toBool(false);
                if (newDate.isValid()) {
                    p.hasNewDate = true;
                    p.newDate = newDate;
                }
                p.reason = args.value(QStringLiteral("reason")).toString();
                applyTodoDirect(dataRoot, p, out);
                return true;
            }));

        // ---- 活动监控域（Settings ini + settings.dirty → 主 app sync + 广播） ----
        reg.append(makeTool(
            QStringLiteral("goodybox_activity_settings_get"),
            QStringLiteral("读取活动监控设置（总开关/OCR 快照/空闲阈值/保留天数）。"),
            objectSchema(QJsonObject{}),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const Settings &s = Settings::instance();
                *out = {QJsonObject{{"ok", true},
                                    {"enabled", s.monitorEnabled()},
                                    {"ocr_snapshot", s.monitorOcrSnapshot()},
                                    {"idle_sec", double(s.monitorIdleThresholdSec())},
                                    {"retention_days", double(s.monitorRetentionDays())}},
                        false};
                return true;
            }));
        QJsonObject actSetProps;
        actSetProps.insert(QStringLiteral("enabled"), boolProp(QStringLiteral("总开关")));
        actSetProps.insert(QStringLiteral("ocr_snapshot"), boolProp(QStringLiteral("中文上屏 OCR 快照")));
        actSetProps.insert(QStringLiteral("idle_sec"), intProp(QStringLiteral("判定离开的空闲秒数（10~3600）")));
        actSetProps.insert(QStringLiteral("retention_days"), intProp(QStringLiteral("日志保留天数")));
        reg.append(makeTool(
            QStringLiteral("goodybox_activity_settings_set"),
            QStringLiteral("修改活动监控设置（只传要改的字段，立即生效）。"
                           "总开关涉及隐私，agent 应先复述再执行。"),
            objectSchema(actSetProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                Settings &s = Settings::instance();
                s.beginBatch();
                if (args.contains(QStringLiteral("enabled")))
                    s.setMonitorEnabled(args.value(QStringLiteral("enabled")).toBool());
                if (args.contains(QStringLiteral("ocr_snapshot")))
                    s.setMonitorOcrSnapshot(args.value(QStringLiteral("ocr_snapshot")).toBool());
                if (args.contains(QStringLiteral("idle_sec")))
                    s.setMonitorIdleThresholdSec(qBound(10, args.value(QStringLiteral("idle_sec")).toInt(60), 3600));
                if (args.contains(QStringLiteral("retention_days")))
                    s.setMonitorRetentionDays(qBound(1, args.value(QStringLiteral("retention_days")).toInt(30), 3650));
                s.endBatch();
                touchDirty(dataRoot, QStringLiteral("settings.dirty"));
                *out = {QJsonObject{{"ok", true}, {"note", QStringLiteral("活动监控设置已生效")}},
                        false};
                return true;
            }));

        // activity_daily（T-150 回补）：runActivityDaily 实现一直在 McpTools，
        // T-138 CLI 化时描述符滞留 MCP 死面、CLI 分发漏登记——CLI 面从此缺位，
        // 三件套定时归纳全数「未知工具」空转烧满回合上限报 LoopError（P-134）。
        // 存储定位走 Paths::monitorDir 单一出口（dataRoot 形参不参与存储定位，
        // touchDirty 同口径）
        QJsonObject actDailyProps;
        actDailyProps.insert(QStringLiteral("date"),
                             strProp(QStringLiteral("日期 YYYY-MM-DD，默认今天")));
        actDailyProps.insert(
            QStringLiteral("since"),
            strProp(QStringLiteral("可选：只取该时刻之后的记录（YYYY-MM-DD HH:mm），"
                                   "返回其中最近的 max_lines 条。写日报请传 since 只取增量")));
        actDailyProps.insert(
            QStringLiteral("stream"),
            strProp(QStringLiteral("timeline/keys/textlog/ocrtext/clipboard/all，默认 all")));
        actDailyProps.insert(QStringLiteral("max_lines"),
                             intProp(QStringLiteral("每流最多行数，默认 60，上限 200")));
        reg.append(makeTool(
            QStringLiteral("goodybox_activity_daily"),
            QStringLiteral("读取本机活动监控日志（只存本机）：timeline（窗口时间线，含活跃秒数/键入/"
                           "点击）、keys（键入文本历史流）、textlog（文本镜像，拼音→汉字 replace 全程）、"
                           "ocrtext（中文上屏识别）、clipboard（剪贴板记录）。"
                           "回答「今天干了什么」或写日报时用本工具取数。"
                           "stream 传 all 一次取全部（默认）。写日报请传 since 只取增量，"
                           "不要重复读全天数据。"),
            objectSchema(actDailyProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                Q_UNUSED(dataRoot);
                *out = runActivityDaily(Paths::monitorDir(), args);
                return true;
            }));

        // ---- 收纳盒域 ----
        reg.append(makeTool(
            QStringLiteral("goodybox_box_catalog_get"),
            QStringLiteral("读取桌面收纳盒清单（名称/绑定目录/显隐）。"
                           "用户说「帮我整理桌面文件夹」时先看现状再给方案。"),
            objectSchema(QJsonObject{}),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                // 具名变量承接：临时 BoxCatalog 在 range-init 全表达式末尾析构，
                // 内联「load().boxes()」遍历=悬垂 UAF（2026-11-22 冒烟实锤，主程序
                // BoxModule 先存具名变量故从未发病）
                const BoxCatalog catalog = BoxCatalog::load();
                QJsonArray arr;
                for (const BoxDef &b : catalog.boxes())
                    arr.append(QJsonObject{{"id", b.id},
                                           {"name", b.name},
                                           {"dir", b.dir},
                                           {"hidden", b.hidden},
                                           {"cols", double(b.cols)}});
                *out = McpToolResult{QJsonObject{{"ok", true}, {"boxes", arr}}, false};
                return true;
            }));
        QJsonObject boxAddProps;
        boxAddProps.insert(QStringLiteral("name"), strProp(QStringLiteral("盒显示名")));
        boxAddProps.insert(QStringLiteral("dir"), strProp(QStringLiteral("绑定文件夹绝对路径；缺省=新建托管目录")));
        reg.append(makeTool(
            QStringLiteral("goodybox_box_add"),
            QStringLiteral("新建一个桌面收纳盒（可绑定既有文件夹）。"
                           "桌面整理方案确定后用本工具落地。"),
            objectSchema(boxAddProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QString name2 = args.value(QStringLiteral("name")).toString().trimmed();
                if (name2.isEmpty()) {
                    *out = McpToolResult{err(QStringLiteral("name 必填")), true};
                    return true;
                }
                BoxDef def;
                def.name = name2;
                const QString dir = args.value(QStringLiteral("dir")).toString().trimmed();
                def.dir = dir.isEmpty() ? BoxCatalog::managedDirFor(name2) : dir;
                BoxCatalog catalog = BoxCatalog::load();
                const QString id = catalog.addBox(def); // addBox 内部落盘
                touchDirty(dataRoot, QStringLiteral("box.dirty"));
                *out = {QJsonObject{{"ok", true},
                                    {"id", id},
                                    {"dir", def.dir},
                                    {"note", QStringLiteral("收纳盒已创建（盒内容随主程序实时刷新；"
                                                            "若面板未显示，一次设置变更或重启即出）")}},
                        false};
                return true;
            }));
        QJsonObject boxDelProps;
        boxDelProps.insert(QStringLiteral("id"), strProp(QStringLiteral("盒 id（catalog_get 取）")));
        reg.append(makeTool(
            QStringLiteral("goodybox_box_remove"),
            QStringLiteral("解除一个收纳盒绑定（绝不删除文件夹本身）。"),
            objectSchema(boxDelProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QString id = args.value(QStringLiteral("id")).toString();
                BoxCatalog catalog = BoxCatalog::load();
                if (catalog.indexOf(id) < 0) {
                    *out = McpToolResult{err(QStringLiteral("盒 id 不存在")), true};
                    return true;
                }
                catalog.removeBox(id); // 仅解除绑定，绝不删文件夹
                catalog.save();
                touchDirty(dataRoot, QStringLiteral("box.dirty"));
                *out = {QJsonObject{{"ok", true},
                                    {"note", QStringLiteral("已解除绑定（文件夹本身未动）")}},
                        false};
                return true;
            }));

        // ---- 翻译域（异步 Translator + 事件循环等待，同 OCR 模式） ----
        QJsonObject translateProps;
        translateProps.insert(QStringLiteral("text"), strProp(QStringLiteral("待翻译文本")));
        translateProps.insert(QStringLiteral("target"), strProp(QStringLiteral("目标语言代码，缺省=用户设置的目标语言")));
        reg.append(makeTool(
            QStringLiteral("goodybox_translate_text"),
            QStringLiteral("用 GoodyBox 配置的翻译 API 翻译文本（划词翻译同款管线）。"),
            objectSchema(translateProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QString text = args.value(QStringLiteral("text")).toString();
                if (text.trimmed().isEmpty()) {
                    *out = McpToolResult{err(QStringLiteral("text 必填")), true};
                    return true;
                }
                QString target = args.value(QStringLiteral("target")).toString().trimmed();
                if (target.isEmpty())
                    target = Settings::instance().translateTargetLang();
                Translator translator;
                QString resultText, failure;
                bool ok = false;
                QEventLoop loop;
                QTimer::singleShot(60000, &loop, &QEventLoop::quit);
                QObject::connect(&translator, &Translator::translateFinished, &loop,
                                 [&](bool okR, const QString &res, const QString &errText) {
                                     ok = okR;
                                     resultText = res;
                                     failure = errText;
                                     loop.quit();
                                 });
                translator.translate(text, QStringLiteral("auto"), target, false);
                loop.exec();
                if (!ok) {
                    *out = {QJsonObject{{"ok", false},
                                        {"error", failure.isEmpty() ? QStringLiteral("翻译失败") : failure}},
                            true};
                    return true;
                }
                *out = {QJsonObject{{"ok", true},
                                    {"target", target},
                                    {"result", resultText}},
                        false};
                return true;
            }));

        // ---- 系统域 ----
        reg.append(makeTool(
            QStringLiteral("goodybox_system_info"),
            QStringLiteral("GoodyBox 自身信息（版本/数据目录/模块状态）——回答「GoodyBox 有什么功能/设置在哪」时用。"),
            objectSchema(QJsonObject{}),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const Settings &s = Settings::instance();
                *out = {QJsonObject{{"ok", true},
                                    {"app", QStringLiteral("GoodyBox 智能管家工具箱")},
                                    {"modules",
                                     QJsonObject{{"capture", QStringLiteral("截图 F1")},
                                                 {"pin", QStringLiteral("贴图 F3")},
                                                 {"selection_translate", QStringLiteral("划词翻译")},
                                                 {"activity_monitor", s.monitorEnabled() ? QStringLiteral("活动监控：开")
                                                                                         : QStringLiteral("活动监控：关")},
                                                 {"dsh", QStringLiteral("DeepSeek Harness（桌面端）")},
                                                 {"calendar", QStringLiteral("桌面日历")},
                                                 {"box", QStringLiteral("收纳盒")}}},
                                    {"data_dir", dataRoot},
                                    {"note", QStringLiteral("各功能的设置都可以通过本工具集直接读写")}},
                        false};
                return true;
            }));
        QJsonObject sysGetProps;
        sysGetProps.insert(QStringLiteral("keys"), strProp(QStringLiteral("逗号分隔：autostart,pin_save_dir,hotkeys；缺省=全部")));
        reg.append(makeTool(
            QStringLiteral("goodybox_system_settings_get"),
            QStringLiteral("读取 GoodyBox 全局设置（开机启动/贴图保存目录/各功能热键）。"),
            objectSchema(sysGetProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const Settings &s = Settings::instance();
                const QString keys = args.value(QStringLiteral("keys")).toString();
                const bool all = keys.isEmpty();
                QJsonObject out2;
                if (all || keys.contains(QStringLiteral("autostart")))
                    out2.insert(QStringLiteral("autostart"), s.autoStartEnabled());
                if (all || keys.contains(QStringLiteral("pin_save_dir")))
                    out2.insert(QStringLiteral("pin_save_dir"), s.pinSaveDir());
                if (all || keys.contains(QStringLiteral("hotkeys")))
                    out2.insert(QStringLiteral("hotkeys"),
                                QJsonObject{{"capture_vk", double(s.captureHotKeyVk())},
                                            // 划词翻译热键（原误标 pin_vk；贴图热键 F3 是
                                            // PinModule 硬编码，Settings 里无此配置）
                                            {"selection_translate_vk", double(s.selectionTranslateHotKeyVk())},
                                            // goody_vk：dsh 唤起热键已固定 Ctrl+G（T-088 常量，
                                            // Settings 无此配置；字段名沿用=协议身份）
                                            {"goody_vk", 0x47 /* G */}});
                *out = McpToolResult{QJsonObject{{"ok", true}, {"settings", out2}}, false};
                return true;
            }));
        QJsonObject sysSetProps;
        sysSetProps.insert(QStringLiteral("autostart"), boolProp(QStringLiteral("开机启动")));
        sysSetProps.insert(QStringLiteral("pin_save_dir"), strProp(QStringLiteral("贴图默认保存文件夹")));
        reg.append(makeTool(
            QStringLiteral("goodybox_system_settings_set"),
            QStringLiteral("修改 GoodyBox 全局设置（只传要改的字段，立即生效）。"),
            objectSchema(sysSetProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                Settings &s = Settings::instance();
                s.beginBatch();
                if (args.contains(QStringLiteral("autostart")))
                    s.setAutoStartEnabled(args.value(QStringLiteral("autostart")).toBool());
                if (args.contains(QStringLiteral("pin_save_dir")))
                    s.setPinSaveDir(args.value(QStringLiteral("pin_save_dir")).toString().trimmed());
                s.endBatch();
                touchDirty(dataRoot, QStringLiteral("settings.dirty"));
                *out = {QJsonObject{{"ok", true}, {"note", QStringLiteral("全局设置已生效")}},
                        false};
                return true;
            }));

        // ---- 截图历史域（T-074：截图历史层的 AI 管理面） ----
        QJsonObject capListProps;
        capListProps.insert(QStringLiteral("month"), strProp(QStringLiteral("按月过滤 YYYY-MM；缺省=全部")));
        reg.append(makeTool(
            QStringLiteral("goodybox_capture_history_list"),
            QStringLiteral("列出截图历史（每次张贴自动归档 captures/年-月/，OCR 标注自动补写）。"
                           "用户问「最近截了哪些图/那张图里写了什么」时用。"),
            objectSchema(capListProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QString month = args.value(QStringLiteral("month")).toString();
                if (!month.isEmpty() && !QRegularExpression(QStringLiteral("^\\d{4}-\\d{2}$"))
                                           .match(month)
                                           .hasMatch()) {
                    *out = McpToolResult{err(QStringLiteral("month 格式应为 YYYY-MM")), true};
                    return true;
                }
                const QDir base(dataRoot + QStringLiteral("/captures"));
                QJsonArray entries;
                const auto readLabel = [](const QString &png) {
                    QFile f(png + QStringLiteral(".label.json"));
                    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
                        return QJsonObject();
                    return QJsonDocument::fromJson(f.readAll()).object();
                };
                const auto emitMonth = [&](const QDir &monthDir) {
                    for (const QFileInfo &fi :
                         monthDir.entryInfoList({"*.png"}, QDir::Files, QDir::Name)) {
                        const QJsonObject label = readLabel(fi.absoluteFilePath());
                        QString snippet = label.value(QStringLiteral("ocr")).toString();
                        if (snippet.size() > 160)
                            snippet = snippet.left(160);
                        entries.append(QJsonObject{
                            {"file", fi.absoluteFilePath()},
                            {"size", double(fi.size())},
                            {"modified", fi.lastModified().toString(Qt::ISODate)},
                            {"ocr", snippet},
                            {"labeled", !label.isEmpty()}});
                    }
                };
                if (month.isEmpty()) {
                    for (const QFileInfo &m : base.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
                        emitMonth(QDir(m.absoluteFilePath()));
                } else {
                    emitMonth(QDir(base.filePath(month)));
                }
                *out = McpToolResult{QJsonObject{{"ok", true},
                                                 {"count", double(entries.size())},
                                                 {"captures", entries}},
                                     false};
                return true;
            }));
        QJsonObject capSearchProps;
        capSearchProps.insert(QStringLiteral("query"), strProp(QStringLiteral("关键词（匹配截图 OCR 文本）")));
        reg.append(makeTool(
            QStringLiteral("goodybox_capture_history_search"),
            QStringLiteral("按 OCR 文本搜索截图历史（找「写过 XX 的那张图」）。命中后用图片路径做深度解读。"),
            objectSchema(capSearchProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QString query = args.value(QStringLiteral("query")).toString().trimmed();
                if (query.isEmpty()) {
                    *out = McpToolResult{err(QStringLiteral("query 必填")), true};
                    return true;
                }
                const QDir base(dataRoot + QStringLiteral("/captures"));
                QJsonArray hits;
                int scanned = 0;
                bool limitReached = false;
                for (const QFileInfo &m : base.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                    for (const QFileInfo &lf :
                         QDir(m.absoluteFilePath()).entryInfoList({"*.label.json"}, QDir::Files,
                                                                  QDir::Name)) {
                        ++scanned;
                        QFile f(lf.absoluteFilePath());
                        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
                            continue;
                        const QJsonObject label = QJsonDocument::fromJson(f.readAll()).object();
                        const QString ocr = label.value(QStringLiteral("ocr")).toString();
                        if (ocr.contains(query, Qt::CaseInsensitive)) {
                            const int at = ocr.indexOf(query, 0, Qt::CaseInsensitive);
                            const int snippetStart = qMax(0, at - 60);
                            hits.append(QJsonObject{
                                {"file", label.value(QStringLiteral("file")).toString()},
                                {"snippet", ocr.mid(snippetStart, 160)}});
                            if (hits.size() >= 50) {
                                limitReached = true; // 命中上限（上下文纪律）
                                break;
                            }
                        }
                    }
                    if (limitReached)
                        break;
                }
                // 修复：原实现满 50 条时提前 return true，*out 未赋值——调用方收到
                // 「成功但空结果」。现统一走下方赋值出口（对照 digest_search 风格）
                *out = McpToolResult{QJsonObject{{"ok", true},
                                                 {"query", query},
                                                 {"scanned_labels", double(scanned)},
                                                 {"hits", hits}},
                                     false};
                return true;
            }));

        // ---- 全盘秒搜域（T-093：主进程维护索引并落盘快照，本进程经
        //      SnapshotSearcher 惰性加载快照 + 沿 USN 游标追增量后纯内存查询；
        //      两进程各读各的 USN 日志互不干扰，主线程事件循环零阻塞遍历） ----
        QJsonObject fileSearchProps;
        fileSearchProps.insert(QStringLiteral("query"), strProp(QStringLiteral(
            "搜索词。语法：关键词（文件名子串，多词 AND，支持 * ? 通配符，大小写"
            "不敏感） [path:目录词] [ext:后缀1;后缀2] [size:>10mb|<1gb|1mb..10mb]")));
        fileSearchProps.insert(QStringLiteral("limit"),
                               intProp(QStringLiteral("可选 返回上限，默认 50，最大 200")));
        reg.append(makeTool(
            QStringLiteral("goodybox_search_files"),
            QStringLiteral("全盘文件秒搜（NTFS USN 索引）：按文件名找任意文件。"
                           "「XX 文件在哪/找一下我那个 PPT」类请求用它，命中后拿"
                           "返回的 path 直接打开/读取。仅覆盖 NTFS 本地固定盘。"),
            objectSchema(fileSearchProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QString query = args.value(QStringLiteral("query")).toString().trimmed();
                if (query.isEmpty()) {
                    *out = McpToolResult{err(QStringLiteral("query 必填")), true};
                    return true;
                }
                // QJsonValue::toInt 非数字返 0：借 0 值回退默认 50（上限 200）
                int limit = args.value(QStringLiteral("limit")).toInt();
                if (limit <= 0)
                    limit = 50;
                limit = qMin(limit, 200);
                const SearchQuery q = parseSearchQuery(query);
                if (!q.ok) {
                    *out = McpToolResult{err(q.error), true};
                    return true;
                }
                if (q.isEmpty()) {
                    *out = McpToolResult{err(QStringLiteral("query 无有效搜索词")), true};
                    return true;
                }
                // dataRoot → 查询器进程内复用（快照缓存惰性加载；不同 dataRoot
                // 各建各的实例，单测互不串扰）。std::map 非 QHash：unique_ptr
                // move-only，QHash 节点要求值可拷贝
                static std::map<QString, std::unique_ptr<SnapshotSearcher>> s_searchers;
                auto &searcher = s_searchers[dataRoot];
                if (!searcher)
                    searcher = std::make_unique<SnapshotSearcher>(
                        dataRoot + QStringLiteral("/search-index"));
                const SnapshotSearchOutcome res = searcher->search(q, limit);
                if (!res.ok) {
                    *out = McpToolResult{err(res.error), true};
                    return true;
                }
                QJsonArray results;
                for (const FileSearchResult &r : res.results) {
                    results.append(QJsonObject{{"name", r.name},
                                               {"path", r.path},
                                               {"is_dir", r.isDir}});
                }
                QJsonArray notes;
                for (const QString &n : res.notes)
                    notes.append(n);
                QJsonObject payload{{"ok", true},
                                    {"query", query},
                                    {"total_matches", double(res.totalMatches)},
                                    {"returned", double(results.size())},
                                    {"elapsed_ms", double(res.elapsedMs)},
                                    {"results", results}};
                if (!notes.isEmpty())
                    payload.insert(QStringLiteral("notes"), notes);
                *out = McpToolResult{payload, false};
                return true;
            }));

        // ---- 上下文管理域（AI 自管理目录：千级日志先索引后取文） ----
        reg.append(makeTool(
            QStringLiteral("goodybox_digest_list"),
            QStringLiteral("列出全部日报/月报清单（名称/时间/标题）。"
                           "用户问「我之前哪天写过什么/找一下某个事」时，先查本目录定位，"
                           "再用 goodybox_digest_read_daily 按需读单篇——不要整批读入。"),
            objectSchema(QJsonObject{}),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QString dshBaseDir = dataRoot + QStringLiteral("/dsh");
                const QJsonArray items = digestInventory(dshBaseDir);
                *out = {QJsonObject{{"ok", true},
                                    {"count", double(items.size())},
                                    {"items", items}},
                        false};
                return true;
            }));
        QJsonObject searchProps;
        searchProps.insert(QStringLiteral("query"), strProp(QStringLiteral("关键词（逐文件包含匹配）")));
        searchProps.insert(QStringLiteral("scope"), strProp(QStringLiteral("daily/monthly/all，默认 all")));
        reg.append(makeTool(
            QStringLiteral("goodybox_digest_search"),
            QStringLiteral("全文搜索所有日报/月报（返回命中文件与行）。"
                           "找事/回忆上下文时用：先 search 定位文件，再按需读取。"),
            objectSchema(searchProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                const QString dshBaseDir = dataRoot + QStringLiteral("/dsh");
                const QString query = args.value(QStringLiteral("query")).toString().trimmed();
                if (query.isEmpty()) {
                    *out = McpToolResult{err(QStringLiteral("query 必填")), true};
                    return true;
                }
                QString scope = args.value(QStringLiteral("scope")).toString(QStringLiteral("all"));
                if (scope != QLatin1String("daily") && scope != QLatin1String("monthly")
                    && scope != QLatin1String("all"))
                    scope = QStringLiteral("all");
                QJsonArray hits;
                int scanned = 0;
                const auto scanDir = [&](const QDir &d, const QString &kind) {
                    for (const QFileInfo &fi : d.entryInfoList({"*.md"}, QDir::Files, QDir::Name)) {
                        ++scanned;
                        QFile f(fi.absoluteFilePath());
                        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
                            continue;
                        int lineNo = 0;
                        QStringList matched;
                        while (!f.atEnd() && matched.size() < 5) {
                            ++lineNo;
                            const QString line = QString::fromUtf8(f.readLine());
                            if (line.contains(query, Qt::CaseInsensitive))
                                matched << QStringLiteral("L%1: %2").arg(lineNo).arg(line.trimmed().left(160));
                        }
                        if (!matched.isEmpty())
                            hits.append(QJsonObject{{"kind", kind},
                                                    {"name", fi.fileName()},
                                                    {"matches", QJsonArray::fromStringList(matched)}});
                        if (hits.size() >= 100) // 命中上限（上下文纪律）
                            return;
                    }
                };
                if (scope == QLatin1String("all") || scope == QLatin1String("daily"))
                    scanDir(QDir(dshBaseDir + QStringLiteral("/daily")), QStringLiteral("daily"));
                if (scope == QLatin1String("all") || scope == QLatin1String("monthly"))
                    scanDir(QDir(dshBaseDir + QStringLiteral("/monthly")), QStringLiteral("monthly"));
                *out = {QJsonObject{{"ok", true},
                                    {"query", query},
                                    {"scanned_files", double(scanned)},
                                    {"hits", hits}},
                        false};
                return true;
            }));

        // digest 读写四件（T-150 回补，与 activity_daily 同因 P-134）：run* 实现
        // 与旧名归一（McpModules::mcpNormalizeToolName）都在，仅 CLI 分发缺位。
        // 存储定位走 Paths::digestDir 单一出口（= 桌面读侧 dataRoot()/dsh 同源）
        QJsonObject writeDailyProps;
        writeDailyProps.insert(QStringLiteral("date"), strProp(QStringLiteral("日期 YYYY-MM-DD")));
        writeDailyProps.insert(QStringLiteral("markdown"),
                               strProp(QStringLiteral("日报正文（Markdown）")));
        reg.append(makeTool(
            QStringLiteral("goodybox_digest_write_daily"),
            QStringLiteral("写入指定日期的「本日工作记录」（Markdown）。这是 GoodyBox "
                           "桌面日历摘要链路的约定路径：写完后日历面板对应日期格会出现摘要链接。"
                           "日报任务成文后必须经本工具落盘。"),
            objectSchema(writeDailyProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                Q_UNUSED(dataRoot);
                *out = runWriteDailyDigest(Paths::digestDir(), args);
                return true;
            }));
        QJsonObject readDailyProps;
        readDailyProps.insert(QStringLiteral("date"), strProp(QStringLiteral("日期 YYYY-MM-DD")));
        reg.append(makeTool(
            QStringLiteral("goodybox_digest_read_daily"),
            QStringLiteral("读取指定日期的「本日工作记录」内容（月报汇总时逐日取数用）。"),
            objectSchema(readDailyProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                Q_UNUSED(dataRoot);
                *out = runReadDailyDigest(Paths::digestDir(), args);
                return true;
            }));
        QJsonObject writeMonthlyProps;
        writeMonthlyProps.insert(QStringLiteral("year"), intProp(QStringLiteral("四位年份，默认当前年")));
        writeMonthlyProps.insert(QStringLiteral("month"), intProp(QStringLiteral("1-12，默认当前月")));
        writeMonthlyProps.insert(QStringLiteral("markdown"), strProp(QStringLiteral("月报正文（Markdown）")));
        reg.append(makeTool(
            QStringLiteral("goodybox_digest_write_monthly"),
            QStringLiteral("写入指定月份的工作月报（Markdown，滚动更新当月）。"
                           "月报链接展示在桌面日历左上角。"),
            objectSchema(writeMonthlyProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                Q_UNUSED(dataRoot);
                *out = runWriteMonthlyDigest(Paths::digestDir(), args);
                return true;
            }));
        QJsonObject readMonthlyProps;
        readMonthlyProps.insert(QStringLiteral("year"), intProp(QStringLiteral("四位年份，默认当前年")));
        readMonthlyProps.insert(QStringLiteral("month"), intProp(QStringLiteral("1-12，默认当前月")));
        reg.append(makeTool(
            QStringLiteral("goodybox_digest_read_monthly"),
            QStringLiteral("读取指定月份的工作月报内容。"),
            objectSchema(readMonthlyProps),
            [](const QString &dataRoot, const QJsonObject &args, McpToolResult *out) {
                Q_UNUSED(dataRoot);
                *out = runReadMonthlyDigest(Paths::digestDir(), args);
                return true;
            }));

        // T-120 拆分：模块归属按名前缀整表派生（新增工具只管按既有前缀纪律
        // 命名，归属自动正确；跨域新前缀须在 moduleOf 补一行）
        const auto moduleOf = [](const QString &n) -> const char * {
            if (n.startsWith(QLatin1String("goodybox_calendar_")))
                return "calendar";
            if (n.startsWith(QLatin1String("goodybox_todo_")))
                return "todo";
            if (n.startsWith(QLatin1String("goodybox_activity_")))
                return "activity"; // settings_get/set + activity_daily（T-150 回补）
            if (n.startsWith(QLatin1String("goodybox_box_")))
                return "box";
            if (n.startsWith(QLatin1String("goodybox_translate")))
                return "translate";
            if (n.startsWith(QLatin1String("goodybox_system")))
                return "system";
            if (n.startsWith(QLatin1String("goodybox_capture_history")))
                return "capture";
            if (n.startsWith(QLatin1String("goodybox_search_files")))
                return "search";
            if (n.startsWith(QLatin1String("goodybox_digest")))
                return "digest";
            return "core"; // 新前缀漏登记时落 core（不出现在任何模块 server）
        };
        for (DomainToolEntry &e : reg)
            e.module = moduleOf(e.name);
        return reg;
    }();
    return registry;
}

} // namespace

QJsonArray domainToolDescriptors()
{
    return domainToolDescriptors(QString());
}

QJsonArray domainToolDescriptors(const QString &moduleId)
{
    QJsonArray tools;
    for (const DomainToolEntry &e : domainToolRegistry()) {
        if (!moduleId.isEmpty() && e.module
            && moduleId != QLatin1String(e.module))
            continue; // T-120 拆分：只暴露本模块的域工具（id 空 = 全量）
        tools += QJsonObject{{"name", e.name},
                             {"description", e.description},
                             {"module", e.module ? QString::fromLatin1(e.module) : QString()},
                             {"inputSchema", e.inputSchema}};
    }
    return tools;
}

bool runDomainTool(const QString &monitorBaseDir, const QString &dataRoot,
                   const QString &name, const QJsonObject &args, McpToolResult *out)
{
    Q_UNUSED(monitorBaseDir); // 现有域工具均不使用（参数为协议层统一入口签名保留）
    for (const DomainToolEntry &e : domainToolRegistry()) {
        if (e.name == name)
            return e.handler(dataRoot, args, out);
    }
    return false; // 未命中 → 协议层回落核心工具（命中前不动 *out）
}

// 心跳触碰：tools/call 每次调用（协议身份保留；进程内呼吸消费随悬浮球退役）
void touchMcpHeartbeat(const QString &dataRoot)
{
    QFile f(dataRoot + QStringLiteral("/mcp.heartbeat"));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(QByteArray::number(QDateTime::currentMSecsSinceEpoch()));
}

} // namespace goodybox
