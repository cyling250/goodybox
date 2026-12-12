#include "ExternalSyncWatcher.h"

#include "core/paths/Paths.h"

#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QFileInfo>

namespace goodybox {

ExternalSyncWatcher::ExternalSyncWatcher(const QString &dataRoot, QObject *parent)
    : QObject(parent)
{
    // T-147：监听根改 Paths::dirtyRoot()（单层 env 固定根，与 CLI 的
    // touchDirty 落点同源）——原 dataRoot（QStandardPaths 双层）与 CLI
    // 进程的漂移目录不同源，CLI 的 dirty 标记从未被本监听看见
    const QString watchRoot = Paths::dirtyRoot();
    auto *watcher = new QFileSystemWatcher(this);
    QDir().mkpath(watchRoot); // 目录级监听：dirty 文件可能尚不存在
    watcher->addPath(watchRoot);

    connect(watcher, &QFileSystemWatcher::directoryChanged, this, [this, watchRoot](const QString &) {
        // 目录事件不携带文件名：逐个探测标记文件（事件风暴期 QFile::exists
        // 为元数据探测，开销可忽略；dirty 触发频率 = 人一次对话一条）
        onDataChanged(watchRoot + QStringLiteral("/settings.dirty"));
        onDataChanged(watchRoot + QStringLiteral("/calendar.dirty"));
        onDataChanged(watchRoot + QStringLiteral("/box.dirty"));
    });
}

void ExternalSyncWatcher::onDataChanged(const QString &path)
{
    QFileInfo info(path);
    if (!info.exists())
        return;
    const QString name = info.fileName();
    // dirty 标记读完即删（防重复触发；删除失败仅多一次重入，幂等）。
    // mcp.heartbeat 不在此监听（悬浮球退役后无进程内消费方；mcp_server
    // 侧写入保留——协议身份，见「删球留热键」裁决 2026-11-30）
    QFile::remove(path);
    if (name == QLatin1String("settings.dirty"))
        emit settingsDirty();
    else if (name == QLatin1String("calendar.dirty"))
        emit calendarDirty();
    else if (name == QLatin1String("box.dirty"))
        emit boxDirty();
}

} // namespace goodybox
