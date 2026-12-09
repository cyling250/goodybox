#pragma once

#include <QDate>
#include <functional>
#include <QObject>
#include <QPointer>
#include <QPoint>
#include <optional>

#include "core/calendar/CalendarLayout.h"
#include "core/calendar/CalendarSettings.h"
#include "core/calendar/CalendarTaskStore.h"
#include "core/calendar/TodoScheduler.h" // TodoDue（代办提醒三槽签名，T-088）
#include "core/sync/SyncTypes.h"         // SyncItem/SyncEntry（同步两槽签名，T-130）
#include "ui/calendar/CalendarRenderer.h"
#include "ui/shared/DesktopSurfaceHost.h"

class QTimer;

namespace goodybox {

class GlobalMouseHook;

// ============================================================
// 桌面日历面板（T-059 从 CalendarHostWidget 抽取日历业务，骨架移交
// DesktopSurfaceHost；交互/渲染语义照搬 rlqd CalendarClone/HostForm.cs）。
// 时钟（跨日重绘）/ 壁纸 30s 刷新两定时器归面板；注入/看门狗/事件路由/
// 整帧发布归表面宿主。悬停/点击/双击命中经 CalendarLayout 分发到翻页、
// 调整、编辑器。坐标约定：布局/事件/画布一律物理像素，仅 Qt 原生弹窗
// 定位处除以 dpr。
// ============================================================
class CalendarPanel : public QObject, public DesktopPanel
{
    Q_OBJECT
public:
    explicit CalendarPanel(QObject *parent = nullptr);
    ~CalendarPanel() override;

    // ---- DesktopPanel ----
    QRect rectPhysical() const override;
    QImage *frame() override;
    void render(bool force = false) override;
    void onMove(const QPoint &p) override;
    void onLeave() override;
    void onClick(const QPoint &p) override;
    void onDoubleClick(const QPoint &p) override;
    void onDutyStarted() override;
    void onDutyStopped() override;

    // ---- 模块 / 设置页入口 ----
    void showCalendar(); // 取消隐藏 + 渲染
    // 进入调整模式：弹 DesktopAdjustOverlay，期间 render()/事件被 m_adjusting 抑制，
    // 确认/取消/销毁三回调语义见 .cpp
    void enterAdjustMode();
    // 设置页保存日历设置后调用：重读 settings.json 并重绘
    void reloadSettings();
    // 托盘入口：内容搜索弹窗（trackModal），accept 后跳目标月并按 G-06 校验决定是否开编辑器
    void searchTasks();
    // 托盘入口：选日期弹窗（trackModal），accept 后仅翻到所选月（不开编辑器）
    void pickDate();
    // 六槽位实现：原生文件对话框 + JSON 导入导出（对话框不经 trackModal，
    // 模态抑制靠 eventsAccepted 的 activeModalWidget 兜底，T-062 G-10）
    void exportTasks();
    void importTasks();

    // ---- 待办云同步两槽（T-130；SyncModule 经 AppServices 槽调用） ----
    // 快照准备：懒载任务库 + 空缺 id 补齐（有补则落盘）+ 拍平 ai 外全部条目。
    // 读任务库唯一入口（takeDueTodos 的懒补 id 只覆盖到期扫描路径，同步要
    // 全量补齐——旧档无 id 条目首次同步前补 id，协议前置）
    QVector<SyncEntry> syncPrepare();
    // 远端变更逐条合并：uuid 命中原位更新（date 变更即搬家，ai/notified 本地
    // 态保留现值）、未命中插入（本地态取默认）、墓碑按 uuid 移除；随后原子
    // 落盘 + 重绘。写任务库唯一远端入口（绝不旁路直写 tasks.json）
    bool applySyncChanges(const QVector<SyncItem> &changes);

    // ---- 代办提醒三槽（T-088；宿主 TodoReminder 控制器 30s 节拍调用） ----
    // 扫描"现在应提醒"的代办并标记 notified（唯一 notified 写入口）；顺带
    // 懒派发条目 id（旧档条目补 id 落盘）。全局提前量取面板缓存设置
    QVector<TodoDue> takeDueTodos(const QDateTime &now);
    // 提醒弹窗回写：按条目 id 定点完成 / 稍后（清 notified，宿主管 snooze 时长）
    bool completeTodo(const QDate &date, const QString &id);
    bool snoozeTodo(const QDate &date, const QString &id);
    // 全局默认提前量（提醒扫描折叠用；reloadSettings 后即为最新值）
    int remindLeadDefault() const { return m_settings.remindLeadMinutes; }

    // ---- Goody 工作摘要（T-067；CalendarModule 注入 DshModule 查询槽） ----
    // 注入摘要查询槽（DshModule 发布；注入即强制刷新一次缓存）
    void setDigestQuery(std::function<QString(int year, int month, int day)> daily,
                        std::function<QString(int year, int month)> monthly);
    // 重建显示月的摘要缓存并重绘。force=false 时同月直接跳过（render 热路径
    // 去重）；翻月/dshSummariesChanged 信号走 force=true
    void refreshSummaries(bool force);

private:
    // 调整预览帧渲染（T-063 移植）：仅面板尺寸变化才重渲染（节流），移动模式
    // overlay 平移既有帧——桌面擦除链路退出拖动感知路径（跟手天花板）
    void updateAdjustPreview(bool force);
    // 渲染公共体（S-04）：hover/hint 为真实悬停值时画悬停反馈；suppressIfAdjusting
    // 时调整模式直接跳过（覆盖层自绘装饰）。commitDirty 空 = 整帧提交（默认）；
    // 悬停级小改动带脏矩形提交（对齐 BoxPanel 先例，T-071）
    void renderFrame(const QPoint &hover, const QString &hoverHint, bool suppressIfAdjusting,
                     const QRect &commitDirty = QRect());
    // 悬停语义目标 → 可视矩形（脏矩形计算用）：头部按钮/引导胶囊/月报链接，
    // 未命中的项不计入（P-063 口径：按会改变画面的语义目标计）
    QRect hoverVisualRect(int headerIdx, const QString &hint, bool monthHov) const;
    // 秒级跨日检测：仅日期变化才重绘；正处显示月则跟随跳到新月
    void tickClock();
    // 把设置矩形钳回主屏内（宽高下限 520/420），screen 无效时跳过
    void clampSettings();
    // 屏幕布局变化自愈（T-076）：拔屏/改分辨率/主屏切换时把日历矩形按新旧
    // 屏比例映射到新归属屏（200ms 防抖合并三源信号连发）
    void onScreenLayoutChanged();
    // 主屏 DPR 变化自愈（T-077b）：150%↔100% 切换时重建渲染器 + 日历视觉
    // 矩形等比重映射（物理 rect 相同而视觉占屏比变化）
    void onDprChanged();
    QPoint logicalPos(const QPoint &physical) const; // 物理 → Qt 逻辑
        void openEditor(const QDate &date, const QRect &cell); // 双击格子 → 当日代办面板
    // 模态信息框（trackModal 托管，show 后再居中）
    void showInfo(const QString &title, const QString &text);
    // 悬停按语义目标重绘（P-063）：仅头部按钮下标/胶囊文案变化才 render
    void updateHover(const QPoint &p);
    // 单击分发：头部翻页/调整 → 月报链接（T-067）→ 胶囊消失 → 格子（仅消引导）
    void handleSingleClick(const QPoint &p);
    // 双击显示月格子 → 打开当日代办面板（T-088：原纯文本日程编辑器退役）
    void handleDoubleClick(const QPoint &p);
    void trackModal(QWidget *w);
    void centerOnPanel(QWidget *w);
    // 任务库懒载（同步两槽用：duty 未启动时直接从磁盘载入，T-130）
    void ensureStoreLoaded();
    // explorer 转发事件是否放行。m_modal 管 trackModal 弹窗；原生文件对话框
    // 自带模态循环不经 trackModal，用 activeModalWidget 兜底（T-062 G-10 修复）
    bool eventsAccepted() const;

    QImage m_staging; // 面板私有整帧（渲染完成后经 surface 合成发布）
    std::unique_ptr<CalendarRenderer> m_renderer;
    CalendarSettings m_settings;
    CalendarTaskStore m_store;
    bool m_storeLoaded = false; // 任务库是否已从磁盘载入（duty 未启动时同步槽懒载）
    QDate m_today;
    int m_year = 0;
    int m_month = 0;
    std::optional<CalendarLayout> m_layout;
    QPoint m_hover = QPoint(-9999, -9999); // 无悬停哨兵，与 onLeave 清理值一致（S-11）
    QString m_hoverHint;
    int m_lastHeaderHover = -1;
    bool m_modal = false;
    bool m_adjusting = false;
    QRect m_screenNative;  // 日历归属屏物理矩形（虚拟桌面坐标；中心落在哪屏归哪屏）
    QTimer *m_screenDebounce = nullptr; // 屏幕布局变化防抖（200ms 合并连发）
    qreal m_lastDpr = 0.0; // 上次渲染器 dpr（onDutyStarted 初始化；0=未就绪）
    bool m_hiddenDuringAdjust = false; // 调整期间桌面层日历隐藏（槽置空，预览在覆盖层）
    QImage m_adjustPreview;  // 调整预览帧（面板 + 四周 32px 阴影/发光余量）
    qint64 m_previewMs = 0;  // 预览渲染节流：上次渲染时刻
    bool m_previewPending = false; // 节流补帧定时器在飞
    QPointer<QWidget> m_modalWidget;
    QTimer *m_clock = nullptr;
    GlobalMouseHook *m_editorHook = nullptr; // 日程编辑器外点关闭兜底（随编辑器装卸）
    std::function<QString(int, int, int)> m_digestQuery; // Goody 查询槽转发（可空）
    std::function<QString(int, int)> m_monthlyQuery;
    CalendarDigestView m_digestView; // 显示月的摘要缓存（渲染唯一数据源）
    QString m_digestViewMonth;       // 缓存对应月份键（热路径去重）
    bool m_lastMonthLinkHov = false; // 月报链接悬停态（变化才重绘）
};

} // namespace goodybox
