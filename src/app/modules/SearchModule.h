#pragma once

#include "../IFeatureModule.h"

#include <QObject>

namespace goodybox {

class AppServices;
class SearchEngine;
class SearchWindow;

// ============================================================
// 全盘文件秒搜模块（T-093，Everything 式）：
//   * 引擎：$MFT 直读建索引 + USN 日志实时增量 + 快照持久化
//    （core/search/SearchEngine，worker 线程，GUI 线程零磁盘 IO）；
//   * 界面：Spotlight 迷你搜索框（ui/search/SearchWindow）；
//   * 热键：唤起/隐藏（默认 Ctrl+Q，T-097 起设置页可配）——入口仅热键
//    （2026-12-01 用户指示撤托盘项），设置页「全盘秒搜」组带状态/重建；
//   * MCP：goodybox_search_files 工具经快照免线程查询
//    （core/search/SnapshotSearcher，注册见 McpToolsDomain）。
// ============================================================
class SearchModule : public QObject, public IFeatureModule
{
    Q_OBJECT
public:
    explicit SearchModule(QObject *parent = nullptr);
    QString id() const override { return QStringLiteral("filesearch"); }
    void init(AppServices &services) override;
    void shutdown() override;

private:
    void toggleWindow();

    AppServices *m_services = nullptr;
    SearchEngine *m_engine = nullptr; // parent=this
    SearchWindow *m_window = nullptr; // 顶层窗，模块持有
};

} // namespace goodybox
