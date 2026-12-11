#pragma once

#include <QObject>

class QFileSystemWatcher;

namespace goodybox {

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
