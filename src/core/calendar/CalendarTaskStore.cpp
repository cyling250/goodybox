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
    // QUuid 截 16 位 hex（64 位碰撞域；移动端同口径 8 字节）：生成速率 = 人手
    // 一次一条 / agent 一次一条，旧版 8 位 id 与 16 位共存于存量数据（只改
    // 生成、不改解析——locateTodo 按 id 全等匹配，不校验长度）；同步协议
    // uuid 列为 VARCHAR(64)，无长度约束
    return QUuid::createUuid().toString(QUuid::Id128).left(16);
}

bool isVisibleItem(const CalendarTaskItem &t)
{
    return !t.ai; // T-122：ai 条目用户不可见（唯一出口，见 .h 注释）
}

QVector<CalendarTaskItem> visibleItems(QVector<CalendarTaskItem> tasks)
{
    tasks.erase(std::remove_if(tasks.begin(), tasks.end(),
                               [](const CalendarTaskItem &t) { return t.ai; }),
                tasks.end());
    return tasks;
}

int locateTodo(const QVector<CalendarTaskItem> &items, const QString &id,
               const QString &match)
{
    if (!id.isEmpty()) {
        for (int i = 0; i < items.size(); ++i)
            if (items.at(i).id == id)
                return i;
        return -1;
    }
    if (!match.isEmpty()) {
        for (int i = 0; i < items.size(); ++i)
            if (items.at(i).text.contains(match))
                return i;
    }
    return -1;
}

int visibleRowToStoreIndex(const QVector<CalendarTaskItem> &items, int visibleRow)
{
    if (visibleRow < 0)
        return -1;
    int seen = 0;
    for (int i = 0; i < items.size(); ++i) {
        if (!isVisibleItem(items.at(i)))
            continue; // ai 条目不在可见视图行号序列里
        if (seen == visibleRow)
            return i;
        ++seen;
    }
    return -1;
}

void reorderVisibleRow(QVector<CalendarTaskItem> &items, int fromVisible,
                       int toVisible)
{
    const int from = visibleRowToStoreIndex(items, fromVisible);
    if (from < 0 || toVisible < 0)
        return;
    const CalendarTaskItem moved = items.at(from);
    items.removeAt(from);
    // 移除后的全量表里找「第 toVisible 个可见项」的位置插到它前面；不足
    // toVisible 个可见项（含 toVisible == 可见项数）则追加到表尾
    int insertAt = items.size();
    int seen = 0;
    for (int i = 0; i < items.size(); ++i) {
        if (!isVisibleItem(items.at(i)))
            continue;
        if (seen == toVisible) {
            insertAt = i;
            break;
        }
        ++seen;
    }
    items.insert(insertAt, moved);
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

// 导入档解析（importTasks 专用，批4 ai 口径闭合）：与 fromJson 的唯一差别
// 是对 Ai=true 条目剥离标记——用户导入的条目=用户可见，防外部 JSON 注入
// 幽灵 AI 待办。load() 走 fromJson 不受影响：盘上条目的 ai 标记只在导入时降级
bool CalendarTaskStore::importJson(const QString &json)
{
    if (!fromJson(json))
        return false;
    for (auto it = m_days.begin(); it != m_days.end(); ++it)
        for (CalendarTaskItem &t : it.value())
            t.ai = false;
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

// 导入前备份（D4 护栏）：导入是同键整表替换并落盘，确认弹窗拦得住"手滑"拦
// 不住"导错文件"的后悔——旧 tasks.json 留一份 .bak。先删旧份再复制（QFile::
// copy 遇已存在目标直接失败不覆盖）；备份失败不阻断导入（与 save 失败仅
// qWarning 同取舍，导入本身已经用户确认）
void CalendarTaskStore::backupTasksFile()
{
    const QString path = CalendarSettings::tasksPath();
    if (!QFile::exists(path))
        return; // 首次使用无旧档可备份
    const QString bak = path + QStringLiteral(".bak");
    QFile::remove(bak);
    QFile src(path);
    if (!src.copy(bak))
        qWarning("CalendarTaskStore: 导入前备份 %s → %s 失败：%s",
                 qPrintable(path), qPrintable(bak), qPrintable(src.errorString()));
}

// 全库序列化（仅 save 用）：全量含 ai 条目。exportJson 不再走此处（批4 O-1
// 注释修正：导出经 visibleItems 过滤 ai，两者输出不再字节一致）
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
    // 导出 = 用户文件口径（批4 ai 口径闭合）：ai 条目（用户不可见的 agent
    // 自管条目）不落进用户导出档；盘上 tasks.json 走 save() 不受影响
    QJsonObject root;
    for (auto it = m_days.constBegin(); it != m_days.constEnd(); ++it)
        root.insert(it.key(), tasksToArray(visibleItems(it.value())));
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented));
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
