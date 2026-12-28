#pragma once

#include <QDate>
#include <QHash>
#include <QString>
#include <QVector>

class QJsonObject;

namespace goodybox {

// 代办条目（2026-11-30 由纯文本日程升级，T-088）：text/done/time 三字段与
// rlqd 原格式逐字节兼容（缺新键 = 默认值，旧档无损）；新增字段支撑提醒与
// AGENT 定点操作。聚合初始化 {text, done, time} 三参写法继续可用。
// T-095（2026-12-01）：追加 title/description 卡片双字段——追加在尾部保住
// 既有聚合初始化次序；title 空 = 旧数据，展示回退 displayTitle()=text。
struct CalendarTaskItem
{
    QString text;
    bool done = false;
    QString time;           // 空 = 无时间前缀（全天代办，不参与提醒）
    QString id;             // 条目 id（空 = 旧数据条目；首次经 UI/MCP 触碰时派发）
    int remindMinutes = -1; // 提醒提前量：-1=跟随全局默认，0=不提醒，1..720 覆盖
    bool notified = false;  // 已弹过提醒（防重复；时间/提前量变更时复位）
    QString title;          // 卡片标题（≤10 字软约束，T-095）；空 = 旧档回退 text
    QString description;    // 卡片简介（任意长度，面板展开可见）；空 = 无简介不展开
    bool ai = false;        // T-122：AI 生成（goodybox_todo_add 落盘时强制打标，
                            // 用户手写条目永无此标）——日历渲染/代办面板/内容搜索/
                            // 提醒扫描一律跳过（用户不可见、不弹提醒），MCP
                            // todo_list 照常输出（agent 自管口径）

    // 短随机 id（16 位 hex = 64 位碰撞域，与移动端 8 字节口径对齐）：旧版
    // 8 位 id 存量数据照常解析使用（只改生成、不改解析）
    static QString makeId();

    // 展示标题：新条目 title/text 同值写入，旧档 title 空时回退 text；
    // 格子渲染与卡片标题行共用这一个口径
    QString displayTitle() const { return title.isEmpty() ? text : title; }
};

// 用户可见判定（T-122 ai 口径唯一出口，批4 收口）：ai=true 条目用户不可见
//（日历渲染/代办面板/内容搜索/提醒扫描一律滤除；MCP todo_list 照常输出，
// agent 自管）。谓词版供循环 continue 形态，容器版供拷贝后滤除形态
bool isVisibleItem(const CalendarTaskItem &t);
QVector<CalendarTaskItem> visibleItems(QVector<CalendarTaskItem> tasks);

// date 条目定位（T-122 批4 收口单一实现，McpToolsDomain::findTodoIndex 与
// TodoProposal 两处同构逻辑合并）：id 非空时精确匹配（未命中即 -1，不回退）；
// 否则 match 非空时取 text 子串首条；都未命中返回 -1
int locateTodo(const QVector<CalendarTaskItem> &items, const QString &id,
               const QString &match);

// 可见行下标 → 全量列表下标：代办面板 m_items 经 visibleItems 过滤后，行号
// 与 store 原表下标因 ai 隐藏条目错位（ai 插在前方时行号整体前移）。返回
// 第 visibleRow 个可见条目在全量 items 中的下标；越界返回 -1。面板一切按行
// 写操作（勾选/编辑/删除/提醒/重排）都须先经它换算，否则会改到错位条目
int visibleRowToStoreIndex(const QVector<CalendarTaskItem> &items, int visibleRow);

// 按可见行下标重排（fromVisible/toVisible 均为可见视图口径；toVisible = 移除
// 拖起项后的插入下标）：只调整可见条目相对次序，ai 隐藏条目保持原相对位置
void reorderVisibleRow(QVector<CalendarTaskItem> &items, int fromVisible,
                       int toVisible);

// ============================================================
// 日程存储（照搬 rlqd CalendarClone/AppSettings.cs 的 TaskStore）：
// { "yyyy-MM-dd": [ {Text, Done, Time} ] }，兼容旧格式
// {"All":[{"Key":"yyyy-MM-dd","Value":[...]}]}；空日期自动移除。
// ============================================================
class CalendarTaskStore
{
public:
    // 文件缺失 / 解析失败 → 空库
    static CalendarTaskStore load();
    // 导入前备份（D4 护栏）：tasks.json → tasks.json.bak 单份滚动覆盖；
    // 主档缺失（首次使用）无可备份跳过，失败仅 qWarning 不阻断导入
    static void backupTasksFile();
    // 解析任意 JSON（加载用）；失败返回 false
    bool fromJson(const QString &json);
    // 解析导入档（importTasks 用，批4）：同 fromJson 但剥离 Ai 标记——
    // 用户导入的条目=用户可见（防外部 JSON 注入幽灵 AI 待办）；失败返回 false
    bool importJson(const QString &json);
    // 整文件覆写（Truncate）。新格式无 "All" 包装（旧格式仅读兼容）
    void save() const;
    // 导出字符串：同 save 的新格式，无 "All" 包装
    QString exportJson() const;

    void mergeFrom(const CalendarTaskStore &other); // 同键整表替换 + 落盘

    QVector<CalendarTaskItem> get(const QDate &date) const;
    void set(const QDate &date, const QVector<CalendarTaskItem> &tasks); // 空表删除 + 落盘
    bool hasTasks(const QDate &date) const;

    // 日期键 → 条目列表（无序；搜索界面自行按日期降序排）
    const QHash<QString, QVector<CalendarTaskItem>> &all() const { return m_days; }

    static QString keyFor(const QDate &date) { return date.toString(QStringLiteral("yyyy-MM-dd")); }
    // 键必须恰为 yyyy-MM-dd 且可解析为有效日期
    static bool isDateKey(const QString &key);

private:
    QJsonObject toJsonObject() const; // 全库 → 新格式 JSON（仅 save 用；exportJson 走 visibleItems 过滤 ai，不经此处）

    QHash<QString, QVector<CalendarTaskItem>> m_days;
};

} // namespace goodybox
