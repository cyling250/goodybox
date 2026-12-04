#pragma once

#include <QObject>

class QFileSystemWatcher;

namespace goodybox {

// ============================================================
// ExternalSyncWatcher：跨进程生效协议（T-074 M2.5）。
//
// goodybox_mcp_server（dsh 拉起的独立进程）代表 agent 改写 GoodyBox 的
// 数据文件（GoodyBox.ini / calendar.json / boxes.json）后，在数据目录
// touch 对应的 dirty 标记文件；本 watcher 监听数据目录，按文件名分发：
//   settings.dirty → Settings::syncExternal() + notifySettingsChanged 广播
//                    （各模块经既有 onSettingsChanged 路径重应用）
//   calendar.dirty → calendarApplySettings 能力槽（宿主重载重绘）
//   box.dirty      → notifySettingsChanged（收纳盒重应用；目录结构变更
//                    v1 经重启兜底，M3 加实时重载）
// mcp.heartbeat 不在此列：悬浮球呼吸退役后无进程内消费方（「删球留热键」
// 裁决 2026-11-30）；mcp_server 侧写入保留，属 MCP 协议身份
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
    void todoProposalsDirty(); // T-122：AI 待办提案待裁决（弹裁决对话框）

private:
    void onDataChanged(const QString &path);
};

} // namespace goodybox
