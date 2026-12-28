#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

class QFileSystemWatcher;

namespace goodybox {

// ---- 抽纯决策（D3 测试保护网）：dirty 标记的防抖探测调度与对账分发判定，
// ---- 纯字符串逻辑、可独立调用；构造器 lambda / onDataChanged 委托调用，
// ---- 行为与调用点零变化。用例见 tests/domain_sync.cpp

// 对账触发判定：dirty 标记文件名 → 应广播的信号种类。
// None = 非消费标记（mcp.heartbeat 悬浮球退役后无进程内消费方、
// todo-proposal.dirty 已随 T-138 退役——删除即静默，不广播）
enum class DirtySignal
{
    None,
    Settings,
    Calendar,
    Box
};
inline DirtySignal externalSyncDirtyKind(const QString &fileName)
{
    if (fileName == QLatin1String("settings.dirty"))
        return DirtySignal::Settings;
    if (fileName == QLatin1String("calendar.dirty"))
        return DirtySignal::Calendar;
    if (fileName == QLatin1String("box.dirty"))
        return DirtySignal::Box;
    return DirtySignal::None;
}

// 防抖调度决策：目录事件不携带文件名，事件到达后逐个探测的标记文件清单
//（顺序 = 原实现探测顺序；mcp.heartbeat 不在列，见类注释）
inline QStringList externalSyncDirtyProbePaths(const QString &watchRoot)
{
    return {
        watchRoot + QStringLiteral("/settings.dirty"),
        watchRoot + QStringLiteral("/calendar.dirty"),
        watchRoot + QStringLiteral("/box.dirty"),
    };
}

// ============================================================
// ExternalSyncWatcher：跨进程生效协议（T-074 M2.5）。
//
// goodybox-cli.exe（T-138 起 agent 域接口命令行）与外部工具代表 agent
// 改写 GoodyBox 的数据文件（GoodyBox.ini / calendar/tasks.json /
// boxes.json）后，在数据目录 touch 对应的 dirty 标记文件；本 watcher
// 监听数据目录，按文件名分发：
//   settings.dirty → Settings::syncExternal() + notifySettingsChanged 广播
//                    （各模块经既有 onSettingsChanged 路径重应用）
//   calendar.dirty → calendarApplySettings 能力槽（宿主重载重绘，含任务库
//                    重读——CLI 直写待办的实时生效通道）
//   box.dirty      → notifySettingsChanged（收纳盒重应用；目录结构变更
//                    v1 经重启兜底，M3 加实时重载）
//   todo-proposal.dirty → 已随 T-138 提案裁决制退役（标记不再产生；若旧
//                    残留文件存在会被读后即删，无消费方，静默）
// mcp.heartbeat 不在此列：悬浮球呼吸退役后无进程内消费方（「删球留热键」
// 裁决 2026-11-30）
// ============================================================
class ExternalSyncWatcher : public QObject
{
    Q_OBJECT
public:
    explicit ExternalSyncWatcher(const QString &dataRoot, QObject *parent = nullptr);

signals:
    void settingsDirty();
    void calendarDirty();
    void boxDirty();

private:
    void onDataChanged(const QString &path);
};

} // namespace goodybox
