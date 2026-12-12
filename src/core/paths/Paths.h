#pragma once

#include <QString>

namespace goodybox {

// ============================================================
// Paths：数据目录单一出口（P1-1 路径收口）。全工程任何落盘/读取路径一律
// 从这里取根，禁止各模块自拼 QStandardPaths/环境变量——历史上四套口径
// 并存（dataRoot 双层、calendar/box 单层 env 拼法、~/.dsh 桌面端家），
// P-067/P-073 两次实锤「路径写错=静默写错家」。T-101 起各出口一律
// GoodyBox 口径。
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
    // 主数据根：%LOCALAPPDATA%\GoodyBox\GoodyBox（QStandardPaths::
    // AppLocalDataLocation，org/app 双层，P-067）
    static QString dataRoot();
    static QString monitorDir();  // dataRoot()/monitor（活动监控 JSONL 日志）
    static QString capturesDir(); // dataRoot()/captures（截图历史，按月子目录）
    static QString digestDir();   // dataRoot()/dsh（日报/月报与 dsh 预置标记）
    static QString dshSetupDir(); // dataRoot()/dsh-setup（桌面端安装下载缓存）
    static QString probeDir();    // dataRoot()/probe（主线程探针日志）
    static QString searchIndexDir(); // dataRoot()/search-index（T-093 全盘秒搜索引快照）
    static QString syncDir();     // dataRoot()/sync（T-130 待办云同步：state.json/ca.crt）

    // 单层 env 口径（LOCALAPPDATA 缺失回退家目录）
    static QString calendarDir(); // %LOCALAPPDATA%/GoodyBox/calendar
    static QString boxDir();      // %LOCALAPPDATA%/GoodyBox/box
    // CLI↔桌面 dirty 标记共享根（T-147）：单层 env 口径与 calendarDir 同基——
    // CLI 进程无 applicationName，QStandardPaths::dataRoot() 会漂到独立目录
    //（goodybox-cli/），dirty 标记必须落双进程都能看见的固定位置
    static QString dirtyRoot();   // %LOCALAPPDATA%/GoodyBox

    // GAH 家目录（T-108 蓝图 §7.6：独立家目录与 DSH 隔离；单层 env 口径
    // 与 calendar/box 同源）——GAH_HOME 注入 sidecar，fs 围栏根
    static QString gahHome();

    // agent 收件表目录（T-108 M2 单层 env 口径：%LOCALAPPDATA%/GoodyBox/agent，
    // inbox.json 落此——GoodyBox 侧收件表与 GAH 家目录分置，各归各家）
    static QString agentDataDir();

    // 单测注入：替换 dataRoot 系根（空串 = 恢复默认）
    static void setDataRootOverride(const QString &dir);
};

} // namespace goodybox
