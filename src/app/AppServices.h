#pragma once

#include <QHash>
#include <QObject>
#include <QRect>
#include <QString>
#include <QStringList>
#include <functional>

#include "core/sync/SyncTypes.h" // SyncItem/SyncEntry（同步槽签名，T-130）

class QAction;
class QMenu;

namespace goodybox {

class DesktopSurfaceHost;
class GlobalHotKey;
class RapidOcrService;

// 401 登录失效契约文案（协议 v1.2，批 A2）：失效弹窗与同步状态行同源共用，
// 改文案两处同步生效
inline QString syncAuthLostMessage()
{
    return QStringLiteral("登录已失效，请重新登录");
}

// ============================================================
// 应用级共享服务与贡献点（组合根装配，注入各功能模块）。
//
// 模块只依赖本结构与 core 服务；模块之间互不引用。
// 跨模块交互的两种形式：
//   * 能力槽/共享态（captureActive / captureIntercept / lastCaptureRect）：
//     提供方模块在 init 中写入，消费方模块读取；
//   * 数据流：经组合根用 Qt 信号撮合（模块各自暴露信号，组合根连接）。
//
// 线程与判空口径（统一注明）：下列能力槽/贡献点 std::function 仅主线程调用
//   （提供方 init 装配、shutdown 撤销，全程主线程，无锁）；消费方使用前必须
//   判空——装配间隙/反装配后读空函数即崩（SettingsDialog 各消费点
//   `if (m_services && …)` 先例，R5-08 槽生命周期口径）。
// ============================================================
class AppServices : public QObject
{
    Q_OBJECT
public:
    explicit AppServices(QObject *parent = nullptr);

    // ---- 共享服务（组合根在 initAll 前注入并持有所有权） ----
    GlobalHotKey *hotkey = nullptr;   // 全局热键注册器
    RapidOcrService *ocr = nullptr;  // 共享 OCR 引擎（子进程昂贵，全局唯一）
    // 桌面表面（T-059：注入通道 + 共享画布 + 面板事件路由；贴壁纸类面板共用，
    // 日历/收纳盒模块 registerPanel 到它上面）
    DesktopSurfaceHost *desktopSurface = nullptr;

    // ---- 跨模块能力槽与共享态（提供方：CaptureModule） ----
    // 截图窗口当前是否可见
    std::function<bool()> captureActive;
    // 截图进行中：复制当前截图（含标注）到剪贴板并关闭截图模式，
    // 返回本次选区（全局逻辑矩形）；空闲状态返回空矩形
    std::function<QRect()> captureIntercept;
    // 最近一次确认截图的选区（全局逻辑坐标；CaptureModule 写，PinModule 读）
    QRect lastCaptureRect;

    // ---- 贡献点：桌面日历（CalendarModule 发布；设置页与托盘消费） ----
    std::function<void()> calendarApplySettings; // 设置页保存后：宿主重读设置并重绘
    std::function<void()> calendarOpenSearch;    // 内容搜索
    std::function<void()> calendarPickDate;      // 选择日期
    std::function<void()> calendarExportTasks;   // 导出日程
    std::function<void()> calendarImportTasks;   // 导入日程
    // T-069b 菜单精简：托盘入口撤除后的设置页等价入口
    std::function<void()> calendarAdjust;        // 进入「调整位置和大小」模式
    std::function<bool()> calendarDutyStopped;   // 桌面日历总开关当前是否停用
    std::function<void(bool)> calendarSetDuty;   // 启用/停用桌面日历（桌面表面 duty）
    // 打开应用设置对话框并定位「桌面日历」页（MainWindow 组合根发布）
    std::function<void()> openCalendarSettings;

    // ---- 贡献点：工作摘要（DshModule 发布；桌面日历消费，T-067） ----
    // 指定日期的日摘要文件路径（dsh/daily/<yyyy-MM-dd>.md）；该日无摘要
    // 返回空串。路径即存在性，内容由消费方读（notepad 展示）
    std::function<QString(int year, int month, int day)> dshDailyDigestPath;
    // 指定月份的月报文件路径（dsh/monthly/<yyyy-MM>.md）；无则空串
    std::function<QString(int year, int month)> dshMonthlyDigestPath;
    // ---- 贡献点：GAH 智能体（GahModule 发布；设置页/收件表模块消费，T-108） ----
    // 「GAH 管家随 GoodyBox 常驻」开关切换：开=启看门狗并立即保活一拍；
    // 关=停看门狗并收口侧车（自研 agent 不在跑即完全停摆，无手动唤起面）
    std::function<void(bool)> gahSetKeepAlive;
    // 运行状态行（设置页 1s 轮询读取；进程内枚举/字符串拼装，代价可忽略）
    std::function<QString()> gahEngineStatus;
    // 带 token 的网关地址（http://127.0.0.1:<port>/?token=…；空串=侧车不在
    // 或 URL 未就绪——收件表模块排空前判空）。消费方自行解析 origin+token
    std::function<QString()> gahGatewayUrl;
    // 打开 GAH 网页（设置页对话入口卡；URL 未就绪时先拉起、就绪后补开）
    std::function<void()> gahOpenChat;
    // 网页栏目直达（T-120：原生设置「智能体设置」跳转卡 → ?view=agent）；
    // URL 未就绪时同 gahOpenChat 先拉起后补开
    std::function<void(const QString &view)> gahOpenView;

    // ---- 贡献点：agent 收件表（AgentInboxModule 发布，T-108 M2） ----
    // 事件入收件表（持久 inbox.json，60s 排空拍投 GAH 网关；3 次退避进死信）
    std::function<void(const QString &source, const QString &text)> submitAgentEvent;

    // ---- 贡献点：Always-On 离桌锁屏态与手机加密推送（AlwaysOnModule / SyncModule 发布） ----
    std::function<bool()> isScreenLocked;
    std::function<void(const QString &title, const QString &body)> relayPushDesktopNotice;

    // ---- 托盘死信角标（组合根发布；AgentInboxModule 置数，T-108 M2/D3） ----
    // n>0: 托盘图标合成角标+tooltip；n=0: 还原底图
    std::function<void(int)> agentSetDeadLetterBadge;

    // ---- 贡献点：收纳盒（BoxModule 发布；设置页消费，T-069b 菜单精简） ----
    std::function<void()> boxOpenManager;        // 打开收纳盒管理对话框
    std::function<bool()> boxAnyVisible;         // 当前是否有任一可见收纳盒
    std::function<void(bool)> boxSetVisible;     // 全部显示 / 全部隐藏

    // ---- 贡献点：全盘秒搜（SearchModule 发布；设置页消费，T-097） ----
    std::function<QString()> searchEngineStatus; // 引擎状态行（索引进度/各卷计数）
    std::function<void()> searchEngineRebuild;   // 清快照并全量重建索引

    // ---- 贡献点：待办云同步（T-130；CalendarModule/SyncModule 发布，设置页消费） ----
    // 快照准备（CalendarModule 发布）：懒载任务库 + 空缺 id 补齐（有补则落盘）
    // + 拍平 ai 外全部条目（同步域读任务库唯一入口）
    std::function<QVector<SyncEntry>()> calendarSyncPrepare;
    // 远端变更逐条合并进任务库（CalendarModule 发布；upsert/搬家/墓碑移除 +
    // 原子落盘 + 重绘——同步域写任务库唯一入口，不旁路直写 tasks.json）
    std::function<bool(const QVector<SyncItem> &)> calendarSyncApply;
    // 立即同步（SyncModule 发布；设置页「立即同步」按钮）
    std::function<void()> syncNow;
    // 同步状态行（SyncModule 发布；上次同步/游标/待推/最近错误，设置页轮询显示）
    std::function<QString()> syncStatusLine;
    // 登录（SyncModule 发布；异步回调 err，空串=成功；token 落 ini，密码不落盘）
    std::function<void(const QString &user, const QString &pass,
                       const std::function<void(const QString &)> &)> syncLogin;
    // 注册（SyncModule 发布；邀请码随服务端开关；成功即登录）
    std::function<void(const QString &user, const QString &pass, const QString &invite,
                       const std::function<void(const QString &)> &)> syncRegister;
    // 改密（T-132；成功即换发新 token，其他会话被吊销）
    std::function<void(const QString &oldPass, const QString &newPass,
                       const std::function<void(const QString &)> &)> syncChangePassword;
    // 退出登录（SyncModule 发布；注销 token 并清 ini 凭据）
    std::function<void(const std::function<void(const QString &)> &)> syncLogout;
    // 端到端加密（E2EE）：设置独立加密口令（空串=清除），派生 32B 密钥经 DPAPI 落盘，并触发全量加密同步
    std::function<bool(const QString &passphrase)> syncSetE2eePassphrase;
    std::function<bool()> syncE2eeEnabled;
    // 401 登录失效强制重登弹窗（组合根/UI 层发布，批 A2；SyncModule 消费）：
    // pull/push/wait 任一路感知 401（token 被服务端吊销/改密失效）时由
    // SyncModule::handleAuthLost 触发——模态弹「登录已失效，请重新登录」，
    // 确认后接登录弹窗引导重登。可空判调用（UI 未装配时仅状态行提示）；
    // 去重护栏在 SyncModule 侧（m_authLostPrompted），本槽不自行判重
    std::function<void()> syncAuthLostPrompt;

    // 托盘气泡通知（组合根注入 tray->showMessage 实现）。
    // 模块用于非交互结果反馈（如贴图 OCR 完成/失败），不打断用户当前操作
    std::function<void(const QString &title, const QString &body)> notify;

    // 注册全局热键并绑定回调（热键 id 由本类内部分配并自动路由；
    // 回调在主线程经 activated 信号触发，GUI 操作请自行延迟到事件循环）。
    // name 非空时登记「名字→id」，供 rebindHotKey 按名重绑（T-097 设置页
    // 热键卡片）。返回本类内部分配的注册序 id（>=1，失败同样占位分配）；
    // 失败（通常是热键已被其他程序占用）时记录键名与原因，供组合根在托盘
    // 可见后经 takeFailedHotKeyNames() 弹气泡告知用户。
    // 注意：热键随 GlobalHotKey 析构统一注销；改键走 rebindHotKey（运行期
    // 重绑），无需注销回调
    int registerHotKey(quint32 vk, quint32 modifiers, std::function<void()> triggered,
                       const QString &name = {});

    // 按名重绑热键（T-097 设置页热键卡片）：注销旧绑定 → 注册新组合，
    // 回调路由不变（回调按 id 映射，与键位无关）。新组合注册失败时自动
    // 回滚旧键位并返回 false，失败原因（占用方/冲突）写入 *error；
    // name 未登记返回 false
    bool rebindHotKey(const QString &name, quint32 vk, quint32 modifiers,
                      QString *error = nullptr);

    // 注册失败的热键显示名列表（如 "F1"），取走即清空
    QStringList takeFailedHotKeyNames();

    // 设置对话框保存后的全局通知：有缓存配置/外观需要刷新的模块连接此信号
    void notifySettingsChanged();

signals:
    void settingsChanged();
    // T-067：工作摘要发生变更（日摘要起居注重写 / 月报生成）——
    // 桌面日历连接此信号刷新摘要缓存并重绘
    void dshSummariesChanged();

private slots:
    void onHotKeyActivated(int id);

private:
    QHash<int, std::function<void()>> m_hotkeyCallbacks;
    QHash<QString, int> m_hotkeyIdsByName; // 名字 → 注册序 id（rebindHotKey 查表）
    QStringList m_failedHotKeyNames;
    int m_nextHotKeyId = 1;
    bool m_hotkeyWired = false;
};

} // namespace goodybox
