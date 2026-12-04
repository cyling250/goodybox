// ============================================================
// TodoProposal 实现（协议见 .h）。文件即真相：每提案一个独立 JSON，
// 目录扫描 = 待裁决队列；裁决后删文件即出队（读后即删 dirty 同款纪律）。
// ============================================================

#include "TodoProposal.h"

#include "TodoScheduler.h" // kMaxLeadMinutes（提前量上限，两处同口径）

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>

namespace goodybox {

namespace {

constexpr int kOverdueExpireDays = 2; // 提案过期天数（48h，见 readTodoProposals）

} // namespace

QJsonObject TodoProposal::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), id);
    o.insert(QStringLiteral("tsMs"), double(tsMs));
    o.insert(QStringLiteral("action"), action);
    o.insert(QStringLiteral("date"), date.toString(QStringLiteral("yyyy-MM-dd")));
    o.insert(QStringLiteral("reason"), reason);
    if (action == QLatin1String("add")) {
        o.insert(QStringLiteral("title"), title);
        o.insert(QStringLiteral("text"), text);
        if (!desc.isEmpty())
            o.insert(QStringLiteral("desc"), desc);
        if (!time.isEmpty())
            o.insert(QStringLiteral("time"), time);
        if (remindMinutes != -1)
            o.insert(QStringLiteral("remind_minutes"), double(remindMinutes));
    } else {
        // 定位键与提案自身 id 分名（同键会互相覆盖——T-122 实测）
        if (!targetId.isEmpty())
            o.insert(QStringLiteral("target_id"), targetId);
        if (!targetMatch.isEmpty())
            o.insert(QStringLiteral("match"), targetMatch);
        if (action == QLatin1String("complete"))
            o.insert(QStringLiteral("done"), done);
        if (action == QLatin1String("edit")) {
            if (hasTitle)
                o.insert(QStringLiteral("title"), newTitle);
            if (hasDesc)
                o.insert(QStringLiteral("desc"), newDesc);
            if (hasTime)
                o.insert(QStringLiteral("time"), newTime);
            if (hasRemind)
                o.insert(QStringLiteral("remind_minutes"), double(newRemind));
            if (hasResetReminder)
                o.insert(QStringLiteral("reset_reminder"), true);
        }
        // 现有条目快照（对话框展示「动的是哪条」；读取即固化，防裁决期间漂移）
        o.insert(QStringLiteral("before_title"), beforeTitle);
        o.insert(QStringLiteral("before_text"), beforeText);
        o.insert(QStringLiteral("before_done"), beforeDone);
    }
    return o;
}

TodoProposal TodoProposal::fromJson(const QJsonObject &o)
{
    TodoProposal p;
    p.id = o.value(QStringLiteral("id")).toString();
    p.tsMs = static_cast<qint64>(o.value(QStringLiteral("tsMs")).toDouble(0));
    p.action = o.value(QStringLiteral("action")).toString();
    p.date = QDate::fromString(o.value(QStringLiteral("date")).toString(),
                               QStringLiteral("yyyy-MM-dd"));
    p.reason = o.value(QStringLiteral("reason")).toString();
    if (p.action == QLatin1String("add")) {
        p.title = o.value(QStringLiteral("title")).toString();
        p.text = o.value(QStringLiteral("text")).toString();
        p.desc = o.value(QStringLiteral("desc")).toString();
        p.time = o.value(QStringLiteral("time")).toString();
        p.remindMinutes = o.value(QStringLiteral("remind_minutes")).toInt(-1);
    } else {
        p.targetId = o.value(QStringLiteral("target_id")).toString();
        p.targetMatch = o.value(QStringLiteral("match")).toString();
        if (p.action == QLatin1String("complete"))
            p.done = o.value(QStringLiteral("done")).toBool(true);
        if (p.action == QLatin1String("edit")) {
            if (o.contains(QStringLiteral("title"))) {
                p.hasTitle = true;
                p.newTitle = o.value(QStringLiteral("title")).toString();
            }
            if (o.contains(QStringLiteral("desc"))) {
                p.hasDesc = true;
                p.newDesc = o.value(QStringLiteral("desc")).toString();
            }
            if (o.contains(QStringLiteral("time"))) {
                p.hasTime = true;
                p.newTime = o.value(QStringLiteral("time")).toString();
            }
            if (o.contains(QStringLiteral("remind_minutes"))) {
                p.hasRemind = true;
                p.newRemind = o.value(QStringLiteral("remind_minutes")).toInt(-1);
            }
            p.hasResetReminder = o.value(QStringLiteral("reset_reminder")).toBool(false);
        }
        p.beforeTitle = o.value(QStringLiteral("before_title")).toString();
        p.beforeText = o.value(QStringLiteral("before_text")).toString();
        p.beforeDone = o.value(QStringLiteral("before_done")).toBool(false);
    }
    return p;
}

bool writeTodoProposal(const QString &dir, const TodoProposal &p)
{
    QDir().mkpath(dir);
    // QSaveFile 原子替换（CalendarTaskStore::save 同款，批4）：QFile
    // WriteOnly|Truncate 直写在崩溃/并发读窗口会留半截件，读取侧只能删证
    QSaveFile f(dir + QStringLiteral("/%1.json").arg(p.id));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    f.write(QJsonDocument(p.toJson()).toJson(QJsonDocument::Indented));
    return f.commit();
}

QVector<TodoProposal> readTodoProposals(const QString &dir, qint64 expireMs)
{
    QVector<TodoProposal> out;
    const QFileInfoList files =
        QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files,
                                QDir::Name); // 名字随机 → 读取后按 tsMs 排序
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const QFileInfo &fi : files) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        TodoProposal p = TodoProposal::fromJson(o);
        if (p.id.isEmpty() || !p.date.isValid()) {
            // 坏件删前先改名 .bad 留证（批3 确立纪律，批4 同步到本处）：
            // 半截写入/损坏档不再静默销毁现场；.bad 不匹配 *.json 扫描掩码
            const QString bad = fi.absoluteFilePath() + QStringLiteral(".bad");
            f.close();
            QFile::remove(bad);
            QFile::rename(fi.absoluteFilePath(), bad);
            continue;
        }
        if (expireMs > 0 && now - p.tsMs > expireMs) {
            f.remove(); // 超期自动作废：agent 不在/用户长期未裁决的陈年提案
            continue;
        }
        out.append(p);
    }
    std::sort(out.begin(), out.end(),
              [](const TodoProposal &a, const TodoProposal &b) {
                  return a.tsMs < b.tsMs;
              });
    return out;
}

bool applyTodoProposal(CalendarTaskStore &store, const TodoProposal &p,
                       QString *note)
{
    if (!p.date.isValid()) {
        if (note)
            *note = QStringLiteral("提案日期非法");
        return false;
    }
    QVector<CalendarTaskItem> items = store.get(p.date);

    if (p.action == QLatin1String("add")) {
        CalendarTaskItem item;
        item.text = p.title.isEmpty() ? p.text : p.title;
        item.title = p.title.isEmpty() ? p.text : p.title;
        item.description = p.desc;
        item.time = p.time;
        item.id = CalendarTaskItem::makeId();
        item.ai = true; // T-122：MCP 来源即 AI——打标后日历/提醒全滤（用户不可见）
        // 提前量钳制与 McpToolsDomain::clampRemindMinutes 同口径（负值=跟随全局）
        item.remindMinutes =
            p.remindMinutes < 0 ? -1 : qMin(p.remindMinutes, int(TodoScheduler::kMaxLeadMinutes));
        items.append(item);
        store.set(p.date, items);
        if (note)
            *note = QStringLiteral("已新增 AI 待办「%1」").arg(item.displayTitle());
        return true;
    }

    // 定位走 CalendarTaskStore.h 的 locateTodo 单一实现（批4：与 McpToolsDomain
    // 的 findTodoIndex 同构收口，防两处口径漂移）
    const int at = locateTodo(items, p.targetId, p.targetMatch);
    if (at < 0) {
        if (note)
            *note = QStringLiteral("该日期已无匹配的待办（可能已被裁决或用户改动）");
        return false;
    }

    if (p.action == QLatin1String("complete")) {
        items[at].done = p.done;
        store.set(p.date, items);
        if (note)
            *note = p.done ? QStringLiteral("已标记完成「%1」").arg(items.at(at).displayTitle())
                           : QStringLiteral("已重新打开「%1」").arg(items.at(at).displayTitle());
        return true;
    }
    if (p.action == QLatin1String("delete")) {
        const QString removed = items.at(at).displayTitle();
        items.remove(at);
        store.set(p.date, items);
        if (note)
            *note = QStringLiteral("已删除「%1」").arg(removed);
        return true;
    }
    if (p.action == QLatin1String("edit")) {
        bool remindChanged = false;
        if (p.hasTitle && !p.newTitle.isEmpty()) {
            items[at].title = p.newTitle;
            items[at].text = p.newTitle;
        }
        if (p.hasDesc)
            items[at].description = p.newDesc;
        if (p.hasTime) {
            remindChanged = remindChanged || items[at].time != p.newTime;
            items[at].time = p.newTime;
        }
        if (p.hasRemind) {
            remindChanged = remindChanged || items[at].remindMinutes != p.newRemind;
            items[at].remindMinutes = p.newRemind;
        }
        if (remindChanged || p.hasResetReminder)
            items[at].notified = false; // 提醒参数变了：允许按新参数再提醒
        store.set(p.date, items);
        if (note)
            *note = QStringLiteral("已修改「%1」").arg(items.at(at).displayTitle());
        return true;
    }
    if (note)
        *note = QStringLiteral("未知提案类型：%1").arg(p.action);
    return false;
}

void removeTodoProposal(const QString &dir, const QString &id)
{
    QFile::remove(dir + QStringLiteral("/%1.json").arg(id));
}

} // namespace goodybox
