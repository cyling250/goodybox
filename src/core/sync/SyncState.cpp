#include "SyncState.h"

#include "core/paths/Paths.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSaveFile>

namespace goodybox {

namespace {
constexpr int kStateVersion = 1;

QString statePath() { return Paths::syncDir() + QStringLiteral("/state.json"); }
} // namespace

void SyncState::clear()
{
    cursor = 0;
    items.clear();
    pending.clear();
}

QJsonObject SyncState::toJson() const
{
    QJsonObject root;
    root.insert(QStringLiteral("version"), kStateVersion);
    root.insert(QStringLiteral("cursor"), double(cursor));
    QJsonObject items;
    for (auto it = this->items.constBegin(); it != this->items.constEnd(); ++it)
        items.insert(it.key(), it.value().toJson());
    root.insert(QStringLiteral("items"), items);
    QJsonObject pending;
    for (auto it = this->pending.constBegin(); it != this->pending.constEnd(); ++it)
        pending.insert(it.key(), double(it.value()));
    root.insert(QStringLiteral("pending"), pending);
    return root;
}

void SyncState::fromJson(const QJsonObject &root)
{
    cursor = qint64(root.value(QStringLiteral("cursor")).toDouble(0));
    const QJsonObject items = root.value(QStringLiteral("items")).toObject();
    for (auto it = items.begin(); it != items.end(); ++it) {
        if (!it.value().isObject())
            continue;
        const SyncItem item = SyncItem::fromJson(it.value().toObject());
        if (item.uuid.isEmpty())
            continue;
        this->items.insert(it.key(), item);
    }
    const QJsonObject pending = root.value(QStringLiteral("pending")).toObject();
    for (auto it = pending.begin(); it != pending.end(); ++it) {
        if (!it.value().isDouble())
            continue;
        this->pending.insert(it.key(), qint64(it.value().toDouble(0)));
    }
}

void SyncState::save() const
{
    const QDir dir(Paths::syncDir());
    if (!dir.exists())
        QDir().mkpath(dir.absolutePath());
    QSaveFile f(statePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning("SyncState: 打开 %s 失败：%s", qPrintable(f.fileName()),
                 qPrintable(f.errorString()));
        return;
    }
    f.write(QJsonDocument(toJson()).toJson(QJsonDocument::Compact));
    if (!f.commit())
        qWarning("SyncState: 提交 %s 失败：%s", qPrintable(f.fileName()),
                 qPrintable(f.errorString()));
}

SyncState SyncState::load()
{
    SyncState state;
    QFile f(statePath());
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (doc.isObject()) {
            state.fromJson(doc.object());
            return state;
        }
        // 坏档不覆盖式修复：留证（.bad）后空载继续（下轮对账自愈：游标归零
        // 重拉 + 本地 diff 重推，最坏多推一轮，数据无损）
        f.close();
        const QString bad = statePath() + QStringLiteral(".bad");
        QFile::remove(bad);
        QFile::rename(statePath(), bad);
    }
    return state;
}

} // namespace goodybox
