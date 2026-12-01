#pragma once

#include <QString>

namespace poptools {

// ============================================================
// Paths：数据目录单一出口（P1-1 路径收口）。全工程任何落盘/读取路径一律
// 从这里取根，禁止各模块自拼 QStandardPaths/环境变量——历史上四套口径
// 并存（dataRoot 双层 PopTools\PopTools、calendar/box 单层 env 拼法、
// ~/.dsh 桌面端家），P-067/P-073 两次实锤「路径写错=静默写错家」。
//
// 收口不改值（评审红线）：各出口返回值与历史口径逐一相等，只统一出口、
// 不迁移目录；calendar/box 维持 %LOCALAPPDATA% 单层 env 口径原值，
// 统一层 + 旧数据搬迁是 Phase 4 的事（动用户数据须单独确认）。
//
// 跨进程：mcpserver 进程以同名 setApplicationName/OrganizationName 装配
// （src/mcpserver/main.cpp），dataRoot() 与主进程同值。
//
// 测试注入口：setDataRootOverride 只影响 dataRoot 系出口（monitor/
// captures/digest/dsh-setup/probe）；calendar/box 各有自身 override
// （CalendarSettings/BoxCatalog），互不牵连。非线程安全：路径仅主线程
// 访问（与 Settings 同口径）。
// ============================================================
class Paths
{
public:
    // 主数据根：%LOCALAPPDATA%\PopTools\PopTools（QStandardPaths::
    // AppLocalDataLocation，org/app 双层，P-067）
    static QString dataRoot();
    static QString monitorDir();  // dataRoot()/monitor（活动监控 JSONL 日志）
    static QString capturesDir(); // dataRoot()/captures（截图历史，按月子目录）
    static QString digestDir();   // dataRoot()/dsh（日报/月报与 dsh 预置标记）
    static QString dshSetupDir(); // dataRoot()/dsh-setup（桌面端安装下载缓存）
    static QString probeDir();    // dataRoot()/probe（主线程探针日志）
    static QString searchIndexDir(); // dataRoot()/search-index（T-093 全盘秒搜索引快照）

    // 单层 env 口径（历史原值，收口不改值）：LOCALAPPDATA 缺失回退家目录
    static QString calendarDir(); // %LOCALAPPDATA%/PopTools/calendar
    static QString boxDir();      // %LOCALAPPDATA%/PopTools/box

    // dsh 官方桌面端家（P-073 口径：只认产品实际家 ~/.dsh）
    static QString dshHome();

    // 单测注入：替换 dataRoot 系根（空串 = 恢复默认）
    static void setDataRootOverride(const QString &dir);
};

} // namespace poptools
