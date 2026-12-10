#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QRect>
#include <QString>

namespace goodybox {

// ============================================================
// 桌面日历设置（照搬 rlqd CalendarClone/AppSettings.cs；JSON 持久化，
// 字段逐一同构）。x/y/width/height 为虚拟桌面物理像素（日历所在屏的原生
// 坐标系，矩形整体归属其中心所落的屏幕）。
// 数据落 %LOCALAPPDATA%\GoodyBox\calendar\（GoodyBox 数据目录约定，T-101 起）。
// ============================================================
class CalendarSettings
{
public:
    int x = 640;
    int y = 20;
    int width = 1260;
    int height = 795;
    qreal savedDpr = 0.0; // 保存本 rect 时的主屏 dpr（0=旧档未知）；加载时
                          // 与当前 dpr 比率换算保持视觉布局（T-077b）
    bool hidden = false;
    bool showLunar = true;
    bool showWeekNumbers = true;
    bool showEvents = true;
    bool glassEffect = true;
    int fontScale = 100; // 70-160
    bool showGuide = true;
    QString appearanceTheme = QStringLiteral("paper"); // 配色方向 id（2026-12-10
                      // 四方向制：paper 宣纸墨朱/pine 松烟青瓷/gilt 黛夜鎏金/
                      // dusk 暮山紫；旧档 ink/cloud/sand/obsidian 未知 id
                      // 由 CalendarThemeTokens 回退 paper）
    int appearanceOpacity = 100; // 底板不透明度 20-100（%，仅作用于日历底板
                                 // alpha；文字恒不透明保可读性；旧档缺键 =
                                 // 100 观感不变）
    bool showNextMonthPill = true;
    int remindLeadMinutes = 15; // 代办提醒全局默认提前量（分钟）；0=不提醒；
                                // 上限 720（TodoScheduler::kMaxLeadMinutes，
                                // 消费端钳制）；单条可经 item.remindMinutes 覆盖

    QRect rect() const { return QRect(x, y, width, height); }

    static QString dataDir();      // %LOCALAPPDATA%\GoodyBox\calendar（唯一出口 Paths::calendarDir）
    static QString settingsPath(); // ...\settings.json
    static QString tasksPath();    // ...\tasks.json
    // 数据目录重定向（单测注入 QTemporaryDir 用；空串 = 恢复默认路径）
    static void setDataDirOverride(const QString &dir);

    // 文件缺失 / JSON 损坏 → 返回默认设置（不报错）；损坏档先改名 .bad 留证
    static CalendarSettings load();
    // QSaveFile 原子替换落盘；打开/提交失败 qWarning 留痕（无弹窗路径）
    void save() const;

    // 全设置 → JSON（save 的载荷；与 fromJson 对称）
    QJsonObject toJson() const;
    // 缺键回退默认值（部分损坏仍可读）
    void fromJson(const QJsonObject &o);
};

} // namespace goodybox
