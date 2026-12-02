#include "Paths.h"

#include <QDir>
#include <QStandardPaths>

namespace goodybox {

namespace {
QString g_dataRootOverride; // 单测重定向（非线程安全；数据路径仅主线程访问）
}

// 单层 env 口径共享基（calendar/box 历史同源）：%LOCALAPPDATA%，缺失回退家目录
static QString envDataBase()
{
    QString base = qEnvironmentVariable("LOCALAPPDATA");
    if (base.isEmpty())
        base = QDir::homePath();
    return base;
}

QString Paths::dataRoot()
{
    if (!g_dataRootOverride.isEmpty())
        return g_dataRootOverride;
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
}

QString Paths::monitorDir() { return dataRoot() + QStringLiteral("/monitor"); }

QString Paths::capturesDir() { return dataRoot() + QStringLiteral("/captures"); }

QString Paths::digestDir() { return dataRoot() + QStringLiteral("/dsh"); }

QString Paths::dshSetupDir() { return dataRoot() + QStringLiteral("/dsh-setup"); }

QString Paths::probeDir() { return dataRoot() + QStringLiteral("/probe"); }

QString Paths::searchIndexDir() { return dataRoot() + QStringLiteral("/search-index"); }

QString Paths::calendarDir()
{
    // absolutePath() 归一正斜杠——与 CalendarSettings::dataDir() 历史
    // absolutePath 结果逐字符一致（T-101 起 GoodyBox 口径）
    return QDir(envDataBase() + QStringLiteral("/GoodyBox/calendar")).absolutePath();
}

QString Paths::boxDir()
{
    // 与 BoxCatalog::dataDir() 历史拼法逐字符一致（T-101 改 GoodyBox 口径）
    return QDir::fromNativeSeparators(envDataBase()) + QStringLiteral("/GoodyBox/box");
}

QString Paths::dshHome()
{
    // T-104 托管家单层 env 口径（2026-12-02 用户裁决「DSH 全部纳管」）：
    // 程序在 tools/node|dsh、家在 %LOCALAPPDATA%/GoodyBox/dsh，与用户个人
    // DSH 家彻底隔离；对齐 calendar/box 单层 env 拼法
    return QDir(envDataBase() + QStringLiteral("/GoodyBox/dsh")).absolutePath();
}

QString Paths::gahHome()
{
    // T-108 GAH 家目录（蓝图 §7.6：GAH 用独立家目录，与 DSH 互不触碰）：
    // sidecar 以 GAH_HOME 注入，fs 围栏根=它，会话/收件箱/pidfile 全在管
    return QDir(envDataBase() + QStringLiteral("/GoodyBox/gah")).absolutePath();
}

QString Paths::agentDataDir()
{
    // T-108 M2 收件表目录（对齐 calendar/box 单层 env 拼法）
    return QDir(envDataBase() + QStringLiteral("/GoodyBox/agent")).absolutePath();
}

void Paths::setDataRootOverride(const QString &dir)
{
    g_dataRootOverride = dir;
}

} // namespace goodybox
