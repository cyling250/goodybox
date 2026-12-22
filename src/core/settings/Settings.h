#pragma once

#include <QByteArray>
#include <QColor>
#include <QString>
#include <QStringList>
#include <QSettings>
#include <QPair>
#include <QList>
#include <QGuiApplication>
#include <QStyleHints>

namespace goodybox {

// 应用设置持久化（QSettings 存储于注册表/配置文件）
class Settings
{
public:
    // 单例入口：exe 旁 GoodyBox.ini（随程序分发、便于查看与备份）
    static Settings &instance();

    // 测试/工具注入用：以指定 ini 路径构造独立实例（不影响单例）
    explicit Settings(const QString &iniPath)
        : m_s(iniPath, QSettings::IniFormat)
    {
    }

    // ---- 全局热键（T-097 设置页热键卡片：五个功能全可配，改键即时重绑；
    //      修饰键取 MOD_ALT=0x1/MOD_CONTROL=0x2/MOD_SHIFT=0x4/MOD_WIN=0x8 组合）----
    // 截图热键（默认 F1 无修饰键；修饰键 T-097 起也可配）
    quint32 captureHotKeyVk() const;
    void setCaptureHotKeyVk(quint32 vk);
    quint32 captureHotKeyModifiers() const; // 默认 0（无修饰键，历史口径）
    void setCaptureHotKeyModifiers(quint32 mod);
    // 贴图热键（默认 F3；原为硬编码常量，T-097 起可配）
    quint32 pinHotKeyVk() const;
    quint32 pinHotKeyModifiers() const;
    void setPinHotKey(quint32 vk, quint32 mod);

    // 大模型 API 配置（T-120 起真源 = GAH config.json provider 节——网页
    // 「智能体设置」唯一编辑口；下列 getter 先读 config.json，空则回落 INI
    // 旧键（只读遗档）。setter 保留接口签名但不再被 UI 调用，仍写 INI 以免
    // 破坏既有测试/调用点语义）
    QString apiBaseUrl() const;
    void setApiBaseUrl(const QString &url);
    // INI 旧键直读（跳过 config.json；一次性迁移用，GahModule 调用）
    QString apiBaseUrlRaw() const;

    QString apiKey() const;
    void setApiKey(const QString &key);
    QString apiKeyRaw() const;

    QString apiModel() const;
    void setApiModel(const QString &model);
    QString apiModelRaw() const;

    // API 接口格式："openai"（OpenAI 兼容 /chat/completions，默认）或
    // "anthropic"（Anthropic /v1/messages）
    QString apiFormat() const;
    void setApiFormat(const QString &format);

    // 记忆的目标语言（划词翻译卡片与 OCR 文字栏共用）：用户切换目标语言时立即保存，
    // 下次弹出/自动翻译直接使用记忆值，而不是每次都回到默认中文
    QString translateTargetLang() const;
    void setTranslateTargetLang(const QString &code);

    // 记忆的 LLM 动作（划词卡片动作下拉："translate"/"explain"/"summarize"/"rewrite"，
    // 见 Translator::llmActionKey）
    QString translateAction() const;
    void setTranslateAction(const QString &action);

    // 翻译领域（如"医学 / 法律"）与专有名词翻译对，注入 Translator 的系统提示词
    QStringList translateDomains() const;
    void setTranslateDomains(const QStringList &domains);

    typedef QPair<QString, QString> TermPair; // first=原文, second=译文
    QList<TermPair> translateTerms() const;
    void setTranslateTerms(const QList<TermPair> &terms);

    // 贴图默认保存文件夹（F3 张贴时自动落盘）
    QString pinSaveDir() const;
    void setPinSaveDir(const QString &dir);

    // 开机自启（HKCU\...\Run 注册表项）
    bool autoStartEnabled() const;
    void setAutoStartEnabled(bool on);

    // 颜色模式（T-137 设置页通用外观组）：system 跟随 Windows 深浅色，
    // light/dark 手动钉死。消费口统一走 ThemeColors.h 的 uiColorSchemeDark()
    QString uiColorMode() const; // "system" / "light" / "dark"（缺键/乱值 = system）
    void setUiColorMode(const QString &mode);

    // 划词翻译热键（默认 Ctrl+T，VK_T = 0x54 + MOD_CONTROL；T-097 批注用户
    // 拍板，原 Ctrl+Alt+Shift+X 退役）
    quint32 selectionTranslateHotKeyVk() const;
    quint32 selectionTranslateHotKeyModifiers() const;
    void setSelectionTranslateHotKey(quint32 vk, quint32 modifiers);
    // 唤起 DeepSeek 桌面端热键（默认 Ctrl+G；T-087 曾定死常量，T-097 起可配，
    // 旧 dsh/hotkey* 遗留键仍不读，新键 hotkey/dshVk|dshMod）
    quint32 dshHotKeyVk() const;
    quint32 dshHotKeyModifiers() const;
    void setDshHotKey(quint32 vk, quint32 mod);
    // 全盘文件秒搜热键（默认 Ctrl+Q；T-097 批注用户拍板，原 Alt+Q 退役）
    quint32 searchHotKeyVk() const;
    quint32 searchHotKeyModifiers() const;
    void setSearchHotKey(quint32 vk, quint32 mod);
    // 手动指令卡热键（T-108 M2，默认 Ctrl+Alt+G；设置页键卡随 M3 统一补）
    quint32 agentManualHotKeyVk() const;
    quint32 agentManualHotKeyModifiers() const;

    // ---- 活动监控 ----
    // 总开关（默认关闭；开启即授权文本镜像 + 窗口时间线 + OCR 快照，
    // 钩子常驻，红线2豁免条款见 docs/handover.md）
    bool monitorEnabled() const;
    void setMonitorEnabled(bool on);
    // 输入空闲阈值（秒）：超过即判定离开，时间线段以最后输入时刻收尾
    int monitorIdleThresholdSec() const;
    void setMonitorIdleThresholdSec(int sec);
    // 日志保留天数（钳制 1-3650，非法手改回退 1；过期日目录随启动清理）
    int monitorRetentionDays() const;
    void setMonitorRetentionDays(int days);
    // 中文上屏 OCR 快照（输入法上屏→截前台窗口→OCR→记增量→删图）
    bool monitorOcrSnapshot() const;
    void setMonitorOcrSnapshot(bool on);

    // ---- dsh 常驻服务（T-074：dsh 原样移植，旧 Goody 对话界面的替代） ----
    // 呼出热键 T-087 曾定死 Ctrl+G，T-097 起走全局热键配置（hotkey/dshVk，
    // 见上方热键段；旧 dsh/hotkey* 遗留键仍不读）
    // 大模型 Key 全局唯一（T-096，2026-12-01 用户裁定「全局用一个 API」）：
    // 唯一活槽 = translate/apiKey（翻译/划词/截图翻译共用，默认 DeepSeek
    // 官方端点），只存本机 ini 不入仓库。dsh 官方桌面端走自家账号登录
    //（~/.dsh/.credentials.yaml 平台 token）不消费本 Key——旧 [dsh] apiKey
    // 槽已随 T-078 sidecar 注入链退役，全仓无读取方
    // dsh 常驻窗几何（base64 序列化；空 = 未记忆，取默认尺寸）
    // 待办自动管理（T-089，默认开）：控制 dsh 每小时「待办自动管理」任务
    // 的存在性——开=注入 schedule、关=移除（切换经 dshSyncTodoAutoManage
    // 槽同步 schedule.json；桌面端运行中推迟到下次 GoodyBox 启动补同步）
    bool dshTodoAutoManage() const;
    void setDshTodoAutoManage(bool on);
    // 桌面端保活（T-089 批注追加，默认开）：GoodyBox 启动时后台拉起 dsh
    // 桌面端 + 60s 看门狗断活补拉——三条托管定时任务的执行宿主是桌面端，
    // 桌面端不在则任务全部停摆，保活是它们的可靠性前提
    bool dshDesktopKeepAlive() const;
    void setDshDesktopKeepAlive(bool on);
    // GAH 管家保活（T-108，默认开）：自研智能体侧车 gah/ 的看门狗总开关
    //（拉起/stdout 捕获/60s 断活补拉）；关=停看门狗并收口侧车。模型与
    // key 不设独立页——统一跟随 translate/ 系配置（翻译=GAH 同源，用户决议）
    bool gahKeepAlive() const;
    void setGahKeepAlive(bool on);
    // 发件节流（T-108 M2，ini 键先行、设置页键卡随 M3）：安静时段不弹通知
    //（跨午夜语义），日上限防轰炸
    int agentQuietStartHour() const; // 默认 -1=不启用
    int agentQuietEndHour() const;   // 默认 -1=不启用
    int agentDailyNotifyLimit() const; // 默认 200

    // ---- 更新自查 ----
    // 用户选择"跳过此版本"的 Release 版本号（如 "v0.5.0"）；启动自动检查时
    // 命中则静默，不再弹提示。手动检查不受此键影响
    QString updateIgnoredVersion() const;
    void setUpdateIgnoredVersion(const QString &version);
    // GitHub 访问令牌（私有仓 2026-12-11 起检查更新/资产下载带 Bearer 凭据；
    // 仓库公开可留空 = 匿名访问与旧版一致。token 只存本机 ini 与 API Key
    // 同级保护，不入仓库不入安装包；建议 fine-grained 只读 Contents）
    QString updateGithubToken() const;
    void setUpdateGithubToken(const QString &token);

    // ---- 待办云同步（T-130；凭据纪律：token 只存本机 ini 与 API Key 同级
    //      保护，不入仓库；密码不落盘）----
    // 总开关（默认关；关=模块定时器全停，行为与无同步功能时一致）
    bool syncEnabled() const;
    void setSyncEnabled(bool on);
    // 服务器地址（https://IP 或 http://127.0.0.1:PORT 本地联调；空 = 未配置）
    QString syncServerUrl() const;
    void setSyncServerUrl(const QString &url);
    QString syncUsername() const;
    void setSyncUsername(const QString &name);
    // 登录 token（登录/注册成功后写入；退出登录清空）
    QString syncToken() const;
    void setSyncToken(const QString &token);
    // 服务端分配的设备 id（登录后回填；吊销后 401 → 清空引导重登）
    qint64 syncDeviceId() const;
    void setSyncDeviceId(qint64 id);
    // 设备显示名（登录时上报；默认主机名）
    QString syncDeviceName() const;
    void setSyncDeviceName(const QString &name);
    // 自建 CA 证书路径（TLS 钉扎；空 = 默认 Paths::syncDir()/ca.crt）
    QString syncCaCertPath() const;
    void setSyncCaCertPath(const QString &path);
    // 端到端加密（E2EE）主密钥的 Win32 DPAPI 封装串（明文口令永不落盘）
    QString syncE2eeKeyDpapi() const;
    void setSyncE2eeKeyDpapi(const QString &blob);

    // ---- 批量静默写（T-071）----
    // 区间内所有 setter 不落盘，endBatch 时整 INI 一次性 sync（设置页一次
    // 提交 ~20 个 setter，旧路径逐个整文件重写且全在 GUI 线程）。计数支持
    // 嵌套；区间须在同一调用栈内配对收口
    void beginBatch();
    void endBatch();

    // 外部进程（goodybox_mcp_server）改写 ini 后的通知入口：QSettings sync
    // 会拉入磁盘上的外部变更（T-074 M2.5 跨进程生效协议，配 dirty 文件触发）
    void syncExternal();

private:
    Settings();
    // 落盘并检查可写性（安装到无写权限目录时 sync 静默失败，首次失败告警一次）
    void syncChecked();
    QSettings m_s;
    int m_batchDepth = 0; // 批量静默写嵌套计数
};

// UI 明暗判定唯一出口（T-137 设置页通用外观组「颜色模式」）：跟随系统之外
// 可手动钉死浅色/深色。原 systemSchemeDark() 全部调用点改走此函数——系统
// 深浅色只在「跟随系统」档生效，手动漫档即刻全局换肤。放 Settings.h（core）
// 而非 ui/ThemeColors.h：core/calendar 的主题表便利口同样要吃手动档，
// core 不许反向 include ui
inline bool uiColorSchemeDark()
{
    const QString mode = Settings::instance().uiColorMode();
    if (mode == QLatin1String("light"))
        return false;
    if (mode == QLatin1String("dark"))
        return true;
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
}

} // namespace goodybox
