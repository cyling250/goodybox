#include "CalendarTaskStore.h"

#include "CalendarSettings.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QUuid>
#include <QSaveFile>
#include <algorithm>

namespace goodybox {

namespace {

QJsonArray tasksToArray(const QVector<CalendarTaskItem> &tasks)
{
    QJsonArray arr;
    for (const auto &t : tasks) {
        QJsonObject o;
        o.insert("Text", t.text);
        o.insert("Done", t.done);
        if (!t.time.isEmpty())
            o.insert("Time", t.time);
        // 新字段只在非默认值时写出（旧 rlqd 口径：缺键即默认），旧版程序
        // 读新档不炸、新档体积不膨胀
        if (!t.id.isEmpty())
            o.insert("Id", t.id);
        if (t.remindMinutes != -1)
            o.insert("Remind", t.remindMinutes);
        if (t.notified)
            o.insert("Notified", true);
        if (!t.title.isEmpty())
            o.insert("Title", t.title);
        if (!t.description.isEmpty())
            o.insert("Desc", t.description);
        if (t.ai)
            o.insert("Ai", true); // T-122：缺键即 false（旧档零迁移，旧版读新档不炸）
        arr.append(o);
    }
    return arr;
}

QVector<CalendarTaskItem> tasksFromArray(const QJsonValue &value)
{
    QVector<CalendarTaskItem> out;
    if (!value.isArray())
        return out;
    for (const auto &v : value.toArray()) {
        if (!v.isObject())
            continue;
        const QJsonObject o = v.toObject();
        CalendarTaskItem t;
        t.text = o.value("Text").toString();
        t.done = o.value("Done").toBool(false);
        t.time = o.value("Time").toString();
        t.id = o.value("Id").toString();
        t.remindMinutes = o.value("Remind").toInt(-1);
        t.notified = o.value("Notified").toBool(false);
        t.title = o.value("Title").toString();
        t.description = o.value("Desc").toString();
        t.ai = o.value("Ai").toBool(false);
        out.append(t);
    }
    return out;
}

} // namespace

QString CalendarTaskItem::makeId()
{
    // QUuid 截 8 位 hex：生成速率 = 人手一次一条 / agent 一次一条，碰撞概率可忽略
    return QUuid::createUuid().toString(QUuid::Id128).left(8);
}

bool CalendarTaskStore::isDateKey(const QString &key)
{
    if (key.size() != 10)
        return false;
    const QDate d = QDate::fromString(key, QStringLiteral("yyyy-MM-dd"));
    return d.isValid();
}

bool CalendarTaskStore::fromJson(const QString &json)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    QHash<QString, QVector<CalendarTaskItem>> days;
    const QJsonObject root = doc.object();
    const QJsonValue allValue = root.value("All");
    if (allValue.isArray()) {
        // 旧格式（DesktopCal 导出）：{"All":[{"Key":"yyyy-MM-dd","Value":[...]}]}
        for (const auto &entry : allValue.toArray()) {
            if (!entry.isObject())
                continue;
            const QJsonObject o = entry.toObject();
            const QString key = o.value("Key").toString();
            if (!isDateKey(key))
                continue;
            const QVector<CalendarTaskItem> tasks = tasksFromArray(o.value("Value"));
            days.insert(key, tasks);
        }
    } else {
        for (auto it = root.begin(); it != root.end(); ++it) {
            if (!isDateKey(it.key()))
                continue;
            days.insert(it.key(), tasksFromArray(it.value()));
        }
    }
    m_days = days;
    return true;
}

// 读 tasks.json：文件缺失 = 首次使用，空载（不留证）；解析失败 = 原档改名 .bad
// 留证后空载（与 BoxCatalog 同法，防坏档反复出现且绝不覆盖式修复）
CalendarTaskStore CalendarTaskStore::load()
{
    CalendarTaskStore store;
    QFile f(CalendarSettings::tasksPath());
    if (f.open(QIODevice::ReadOnly)) {
        if (!store.fromJson(QString::fromUtf8(f.readAll()))) {
            // 坏档不覆盖式修复：先留证（.bad），再以默认空载继续
            f.close();
            const QString bad = CalendarSettings::tasksPath() + QStringLiteral(".bad");
            QFile::remove(bad);
            QFile::rename(CalendarSettings::tasksPath(), bad);
            store = CalendarTaskStore();
        }
    }
    return store;
}

// 全库序列化（save/exportJson 共用）：同一遍历顺序、同一序列化器，输出字节一致
QJsonObject CalendarTaskStore::toJsonObject() const
{
    QJsonObject root;
    for (auto it = m_days.constBegin(); it != m_days.constEnd(); ++it)
        root.insert(it.key(), tasksToArray(it.value()));
    return root;
}

// 全量落盘：QSaveFile 原子替换；写失败 qWarning 留痕（无弹窗路径，调用方为高频小数据）
void CalendarTaskStore::save() const
{
    QSaveFile f(CalendarSettings::tasksPath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning("CalendarTaskStore: 打开 %s 失败：%s", qPrintable(f.fileName()),
                 qPrintable(f.errorString()));
        return;
    }
    f.write(QJsonDocument(toJsonObject()).toJson(QJsonDocument::Indented));
    if (!f.commit())
        qWarning("CalendarTaskStore: 提交 %s 失败：%s", qPrintable(f.fileName()),
                 qPrintable(f.errorString()));
}

QString CalendarTaskStore::exportJson() const
{
    return QString::fromUtf8(QJsonDocument(toJsonObject()).toJson(QJsonDocument::Indented));
}

void CalendarTaskStore::mergeFrom(const CalendarTaskStore &other)
{
    for (auto it = other.m_days.constBegin(); it != other.m_days.constEnd(); ++it)
        m_days.insert(it.key(), it.value());
    save();
}

QVector<CalendarTaskItem> CalendarTaskStore::get(const QDate &date) const
{
    return m_days.value(keyFor(date));
}

void CalendarTaskStore::set(const QDate &date, const QVector<CalendarTaskItem> &tasks)
{
    const QString key = keyFor(date);
    if (tasks.isEmpty())
        m_days.remove(key);
    else
        m_days.insert(key, tasks);
    save();
}

bool CalendarTaskStore::hasTasks(const QDate &date) const
{
    return m_days.value(keyFor(date)).size() > 0;
}

} // namespace goodybox
