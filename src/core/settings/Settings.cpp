#include "Settings.h"

#include "core/paths/Paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTime>

namespace goodybox {

// 配置文件存放在可执行文件旁（构建输出/安装目录），随程序打包分发、便于
// 查看（GoodyBox.ini，T-101 起）
Settings::Settings()
    : m_s(QCoreApplication::applicationDirPath() + QStringLiteral("/GoodyBox.ini"),
          QSettings::IniFormat)
{
}

// 开机启动注册表项：HKCU\Software\Microsoft\Windows\CurrentVersion\Run
static QSettings autoStartRegistry()
{
    return QSettings("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                     QSettings::NativeFormat);
}

// 热键修饰键合法性（R3 #13，对照 vk 的 0x01-0xFE 校验）：热键无设置 UI，
// 只能手改 INI——0（无修饰键）会全局吞键，含未知位同理非法。
// 0x1 MOD_ALT | 0x2 MOD_CONTROL | 0x4 MOD_SHIFT | 0x8 MOD_WIN
static bool validHotkeyModifiers(quint32 mod)
{
    return mod != 0 && (mod & ~0xFu) == 0;
}

// ---- 五组热键（capture/pin/selectionTranslate/dsh/search）同构读写的统一
// 模板：此前每组各抄一份校验回退（约 150 行），第 6 个热键再抄 15 行；
// 收拢后新增热键只写单行转发 ----

// 热键 vk 统一读取：0/越界回退默认（vk=0 传进 RegisterHotKey 必然失败，
// 且失败提示会误导为“快捷键被占用”——原 captureVk 注释口径，五键同）
static quint32 readHotkeyVk(const QSettings &s, const char *key, quint32 def)
{
    const quint32 vk = s.value(key, def).toUInt();
    return (vk >= 0x01 && vk <= 0xFE) ? vk : def;
}

// 热键修饰键统一读取：非法（0 或含未知位）回退默认并 qWarning 留痕。
// 日志口径（相对改前）：原仅 selectionTranslate 告警（T-097 遗留不对称），
// 统一后五键同款告警（带各自 key 名）——默认修饰键为 0 的 capture/pin
// 在 INI 无键按缺省读时豁免告警（合法缺省，见函数内），行为值不变
static quint32 readHotkeyMods(const QSettings &s, const char *key, quint32 def)
{
    const quint32 mod = s.value(key, def).toUInt();
    // capture/pin 的默认修饰键就是 0（合法缺省）：全新安装 INI 无键按默认
    // 读不应打「回退默认」告警（恢复改前静默）
    if (mod == 0 && def == 0)
        return mod;
    if (!validHotkeyModifiers(mod)) {
        qWarning("Settings: 非法热键修饰键 %s=0x%x，回退默认", key, mod);
        return def;
    }
    return mod;
}

// 热键双键写（vkKey/modKey 可传 nullptr 只写单键，capture 分离 setter 用）；
// 立即落盘由调用方 syncChecked() 完成——批量延后口径（beginBatch）依赖
// Settings 私有状态，文件级函数无权访问
static void writeHotkey(QSettings &s, const char *vkKey, const char *modKey,
                        quint32 vk, quint32 mods)
{
    if (vkKey)
        s.setValue(vkKey, vk);
    if (modKey)
        s.setValue(modKey, mods);
}

Settings &Settings::instance()
{
    static Settings inst;
    return inst;
}

// 落盘并检查可写性：QSettings::sync 在目录无写权限（如 Program Files）时
// 静默失败，用户改过的设置全部不保存且毫无感知——首次失败时告警一次。
// 批量区间（beginBatch/endBatch）内延后，由 endBatch 统一一次落盘
void Settings::syncChecked()
{
    if (m_batchDepth > 0)
        return; // 批量中：延后到 endBatch
    m_s.sync();
    if (m_s.status() == QSettings::AccessError) {
        static bool warned = false;
        if (!warned) {
            warned = true;
            qWarning("GoodyBox.ini 不可写（目录权限不足？），设置将无法保存");
        }
    }
}

// 批量静默写（T-071）：设置页一次提交连拨 ~20 个控件，旧路径每个 setter
// 尾部一次整 INI 重写（全部在 GUI 线程）。区间内 sync 延后到 endBatch 一次
// 落盘；计数支持嵌套。风险口径：区间异常退出丢的是本次提交（毫秒级跨度），
// 与旧路径单 setter 粒度相比可忽略
void Settings::beginBatch()
{
    ++m_batchDepth;
}

void Settings::endBatch()
{
    if (m_batchDepth > 0 && --m_batchDepth == 0)
        syncChecked();
}

quint32 Settings::captureHotKeyVk() const
{
    // 手改 INI 写入非法值（0/越界）时回退默认：vk=0 传进 RegisterHotKey
    // 必然失败，且失败提示会误导为“快捷键被占用”（统一走 readHotkeyVk）
    return readHotkeyVk(m_s, "hotkey/captureVk", 0x70 /* F1 */); // VK_F1 = 0x70
}

void Settings::setCaptureHotKeyVk(quint32 vk)
{
    writeHotkey(m_s, "hotkey/captureVk", nullptr, vk, 0);
    syncChecked(); // 立即落盘，异常退出也不丢配置
}

quint32 Settings::captureHotKeyModifiers() const
{
    return readHotkeyMods(m_s, "hotkey/captureMod", 0);
}

void Settings::setCaptureHotKeyModifiers(quint32 mod)
{
    writeHotkey(m_s, nullptr, "hotkey/captureMod", 0, mod);
    syncChecked();
}

quint32 Settings::pinHotKeyVk() const
{
    return readHotkeyVk(m_s, "hotkey/pinVk", 0x72 /* F3 */);
}

quint32 Settings::pinHotKeyModifiers() const
{
    return readHotkeyMods(m_s, "hotkey/pinMod", 0);
}

void Settings::setPinHotKey(quint32 vk, quint32 mod)
{
    writeHotkey(m_s, "hotkey/pinVk", "hotkey/pinMod", vk, mod);
    syncChecked();
}

quint32 Settings::dshHotKeyVk() const
{
    return readHotkeyVk(m_s, "hotkey/dshVk", 0x47 /* G */);
}

quint32 Settings::dshHotKeyModifiers() const
{
    return readHotkeyMods(m_s, "hotkey/dshMod", 0x0002 /* MOD_CONTROL */);
}

void Settings::setDshHotKey(quint32 vk, quint32 mod)
{
    writeHotkey(m_s, "hotkey/dshVk", "hotkey/dshMod", vk, mod);
    syncChecked();
}

quint32 Settings::searchHotKeyVk() const
{
    return readHotkeyVk(m_s, "hotkey/searchVk", 0x51 /* Q */);
}

quint32 Settings::searchHotKeyModifiers() const
{
    return readHotkeyMods(m_s, "hotkey/searchMod", 0x0002 /* MOD_CONTROL */);
}

void Settings::setSearchHotKey(quint32 vk, quint32 mod)
{
    writeHotkey(m_s, "hotkey/searchVk", "hotkey/searchMod", vk, mod);
    syncChecked();
}

// GAH config.json provider 节字段读取（T-120）：网页「智能体设置」唯一编辑
// 口后的真源。文件小（KB 级）且调用点均为用户动作路径（翻译/划词），现读
// 不缓存；空 = config 无该字段或缺文件，由调用方回落 INI 旧键
namespace {
QString gahProviderField(const QString &field)
{
    QFile f(Paths::gahHome() + QStringLiteral("/config.json"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject provider = QJsonDocument::fromJson(f.readAll())
                                     .object()
                                     .value(QStringLiteral("provider"))
                                     .toObject();
    return provider.value(field).toString();
}
} // namespace

QString Settings::apiBaseUrl() const
{
    const QString fromCfg = gahProviderField(QStringLiteral("baseURL"));
    return fromCfg.isEmpty()
               ? m_s.value("translate/apiBaseUrl", "https://api.deepseek.com/v1").toString()
               : fromCfg;
}

QString Settings::apiBaseUrlRaw() const
{
    return m_s.value("translate/apiBaseUrl", "https://api.deepseek.com/v1").toString();
}

void Settings::setApiBaseUrl(const QString &url)
{
    m_s.setValue("translate/apiBaseUrl", url);
    syncChecked();
}

QString Settings::apiKey() const
{
    // T-120 起真源 config.json provider.apiKey（网页智能体设置编辑），INI 旧
    // 键只读兜底；默认无 API Key，由用户在网页中填写
    const QString fromCfg = gahProviderField(QStringLiteral("apiKey"));
    return fromCfg.isEmpty() ? m_s.value("translate/apiKey", "").toString() : fromCfg;
}

QString Settings::apiKeyRaw() const
{
    return m_s.value("translate/apiKey", "").toString();
}

void Settings::setApiKey(const QString &key)
{
    m_s.setValue("translate/apiKey", key);
    syncChecked();
}

QString Settings::apiModel() const
{
    const QString fromCfg = gahProviderField(QStringLiteral("model"));
    return fromCfg.isEmpty()
               ? m_s.value("translate/apiModel", "deepseek-v4-flash").toString()
               : fromCfg;
}

QString Settings::apiModelRaw() const
{
    return m_s.value("translate/apiModel", "deepseek-v4-flash").toString();
}

void Settings::setApiModel(const QString &model)
{
    m_s.setValue("translate/apiModel", model);
    syncChecked();
}

// API 接口格式，默认 OpenAI 兼容（存量配置无此键时行为不变）。
// T-062 修复: 读侧加白名单归一——此前原样返回，
// 未知值靠消费端 apiFormatFromSetting 与设置页 findData 双路回退 openai；
// 归一后两条消费路径输出不变
QString Settings::apiFormat() const
{
    const QString v = m_s.value("translate/apiFormat", "openai").toString();
    return (v == "anthropic") ? v : QStringLiteral("openai");
}

// 写侧不校验（UI 下拉只发 openai/anthropic）；读侧 apiFormat 已做白名单归一，
// 手改 ini 乱值无害
void Settings::setApiFormat(const QString &format)
{
    m_s.setValue("translate/apiFormat", format);
    syncChecked();
}

// 记忆的目标语言，默认中文（zh）
QString Settings::translateTargetLang() const
{
    return m_s.value("translate/targetLang", "zh").toString();
}

void Settings::setTranslateTargetLang(const QString &code)
{
    m_s.setValue("translate/targetLang", code);
    syncChecked();
}

// 记忆的 LLM 动作，默认翻译（translate）
QString Settings::translateAction() const
{
    return m_s.value("translate/action", "translate").toString();
}

void Settings::setTranslateAction(const QString &action)
{
    m_s.setValue("translate/action", action);
    syncChecked();
}

QStringList Settings::translateDomains() const
{
    return m_s.value("translate/domains", QStringList()).toStringList();
}

void Settings::setTranslateDomains(const QStringList &domains)
{
    m_s.setValue("translate/domains", domains);
    syncChecked();
}

// 术语对用两个平行的字符串列表存储（termSources/termTargets），
// 避免自选分隔符与术语内容冲突
QList<Settings::TermPair> Settings::translateTerms() const
{
    const QStringList sources = m_s.value("translate/termSources", QStringList()).toStringList();
    const QStringList targets = m_s.value("translate/termTargets", QStringList()).toStringList();
    QList<TermPair> terms;
    const int n = qMin(sources.size(), targets.size());
    for (int i = 0; i < n; ++i)
        terms.append({sources.at(i), targets.at(i)});
    return terms;
}

// 写侧防御：任一侧为空的项丢弃（UI parseTerms 已挡一道，防其他调用方漏网）；
// 两个平行列表等长落盘，读侧按短边截齐
void Settings::setTranslateTerms(const QList<TermPair> &terms)
{
    QStringList sources, targets;
    for (const TermPair &term : terms) {
        if (term.first.isEmpty() || term.second.isEmpty())
            continue;
        sources << term.first;
        targets << term.second;
    }
    m_s.setValue("translate/termSources", sources);
    m_s.setValue("translate/termTargets", targets);
    syncChecked();
}

QString Settings::pinSaveDir() const
{
    // 默认贴图文件夹：软件目录（exe 旁）下的 tempGoodyBox（T-101 改名）
    const QString def = QCoreApplication::applicationDirPath() + "/tempGoodyBox";
    return m_s.value("pin/saveDir", def).toString();
}

void Settings::setPinSaveDir(const QString &dir)
{
    m_s.setValue("pin/saveDir", dir);
    syncChecked();
}

bool Settings::autoStartEnabled() const
{
    return autoStartRegistry().contains("GoodyBox");
}

// 颜色模式（T-137）：system/light/dark 三态；缺键与乱值一律按 system
QString Settings::uiColorMode() const
{
    const QString mode = m_s.value("ui/colorMode").toString();
    if (mode == QLatin1String("light") || mode == QLatin1String("dark"))
        return mode;
    return QStringLiteral("system");
}

void Settings::setUiColorMode(const QString &mode)
{
    if (mode != QLatin1String("light") && mode != QLatin1String("dark")
        && mode != QLatin1String("system"))
        return; // 乱值不落盘（手改 ini 乱值无害，同既有口径）
    m_s.setValue("ui/colorMode", mode);
    syncChecked();
}

void Settings::setAutoStartEnabled(bool on)
{
    QSettings reg = autoStartRegistry();
    if (on) {
        // Run 值要求带引号的可执行文件路径
        const QString exe =
            "\"" + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + "\"";
        reg.setValue("GoodyBox", exe);
    } else {
        reg.remove("GoodyBox");
    }
    reg.sync();
}

// 划词翻译热键：默认 Ctrl+T（VK_T = 0x54, MOD_CONTROL = 0x0002；T-097 批注
// 用户拍板，原 Ctrl+Alt+Shift+X 退役）
quint32 Settings::selectionTranslateHotKeyVk() const
{
    // 非法值回退默认（同 captureVk）
    return readHotkeyVk(m_s, "hotkey/selectionTranslateVk", 0x54 /* T */);
}

quint32 Settings::selectionTranslateHotKeyModifiers() const
{
    return readHotkeyMods(m_s, "hotkey/selectionTranslateMod",
                          0x0002 /* MOD_CONTROL */); // 非法 qWarning 留痕已统一
}

void Settings::setSelectionTranslateHotKey(quint32 vk, quint32 modifiers)
{
    writeHotkey(m_s, "hotkey/selectionTranslateVk", "hotkey/selectionTranslateMod",
                vk, modifiers);
    syncChecked();
}

// ---- 活动监控 ----

bool Settings::monitorEnabled() const
{
    // 默认关闭：键入记录涉及高隐私，必须用户显式授权
    return m_s.value("monitor/enabled", false).toBool();
}

void Settings::setMonitorEnabled(bool on)
{
    m_s.setValue("monitor/enabled", on);
    syncChecked();
}

int Settings::monitorIdleThresholdSec() const
{
    // 钳制 10-3600：过小把思考间隙算成离开，过大失去"离开"语义
    const int v = m_s.value("monitor/idleThresholdSec", 120).toInt();
    return qBound(10, v, 3600);
}

void Settings::setMonitorIdleThresholdSec(int sec)
{
    m_s.setValue("monitor/idleThresholdSec", qBound(10, sec, 3600));
    syncChecked();
}

int Settings::monitorRetentionDays() const
{
    // 钳制 1-3650；0 需手改 INI 才能永久保留（设置页不给永久档，防误设）
    const int v = m_s.value("monitor/retentionDays", 14).toInt();
    return qBound(1, v, 3650);
}

void Settings::setMonitorRetentionDays(int days)
{
    m_s.setValue("monitor/retentionDays", qBound(1, days, 3650));
    syncChecked();
}

bool Settings::monitorOcrSnapshot() const
{
    return m_s.value("monitor/ocrSnapshot", true).toBool();
}

void Settings::setMonitorOcrSnapshot(bool on)
{
    m_s.setValue("monitor/ocrSnapshot", on);
    syncChecked();
}

// ---- DeepSeek Harness ----
// 呼出热键已固定 Ctrl+G（常量在 DshModule）；悬浮球键（dsh/ballEnabled、
// dsh/ballPos）已随「删球留热键」裁决退役，ini 遗留键不再读

bool Settings::dshTodoAutoManage() const
{
    // 默认开（T-089 用户裁决）：AI 每小时自动维护代办
    return m_s.value("dsh/todoAutoManage", true).toBool();
}

void Settings::setDshTodoAutoManage(bool on)
{
    m_s.setValue("dsh/todoAutoManage", on);
    syncChecked();
}

bool Settings::dshDesktopKeepAlive() const
{
    // 默认开（T-089 批注用户拍板"随启动拉起+看门狗"）
    return m_s.value("dsh/desktopKeepAlive", true).toBool();
}

void Settings::setDshDesktopKeepAlive(bool on)
{
    m_s.setValue("dsh/desktopKeepAlive", on);
    syncChecked();
}

bool Settings::gahKeepAlive() const
{
    // 默认开（T-108：GAH 管家随 GoodyBox 常驻，看门狗自动补拉）
    return m_s.value("gah/keepAlive", true).toBool();
}

void Settings::setGahKeepAlive(bool on)
{
    m_s.setValue("gah/keepAlive", on);
    syncChecked();
}

quint32 Settings::agentManualHotKeyVk() const
{
    return readHotkeyVk(m_s, "hotkey/agentManualVk", 0x47 /* G */);
}

quint32 Settings::agentManualHotKeyModifiers() const
{
    return readHotkeyMods(m_s, "hotkey/agentManualMod", 0x0003 /* Ctrl+Alt */);
}

int Settings::agentQuietStartHour() const
{
    return m_s.value("agent/quietStartHour", -1).toInt();
}

int Settings::agentQuietEndHour() const
{
    return m_s.value("agent/quietEndHour", -1).toInt();
}

int Settings::agentDailyNotifyLimit() const
{
    return m_s.value("agent/dailyNotifyLimit", 200).toInt();
}

// T-074 M2.5：MCP 服务器进程改写 ini 后触发（ExternalSyncWatcher → dirty 文件）。
// QSettings 的 sync 会把磁盘上的外部变更合并进本实例，随后各 getter 读到新值
void Settings::syncExternal()
{
    m_s.sync();
}

// ---- dsh 常驻服务（T-074） ----

QString Settings::updateIgnoredVersion() const
{
    return m_s.value("update/ignoredVersion", QString()).toString();
}

void Settings::setUpdateIgnoredVersion(const QString &version)
{
    m_s.setValue("update/ignoredVersion", version);
    syncChecked();
}

QString Settings::updateGithubToken() const
{
    return m_s.value("update/githubToken", QString()).toString();
}

void Settings::setUpdateGithubToken(const QString &token)
{
    m_s.setValue("update/githubToken", token);
    syncChecked();
}

// ---- 待办云同步（T-130）----

bool Settings::syncEnabled() const
{
    // 默认关：同步涉及账号与外网，必须用户显式开启（关=行为与无此功能一致）
    return m_s.value("sync/enabled", false).toBool();
}

void Settings::setSyncEnabled(bool on)
{
    m_s.setValue("sync/enabled", on);
    syncChecked();
}

QString Settings::syncServerUrl() const
{
    return m_s.value("sync/serverUrl", QString()).toString();
}

void Settings::setSyncServerUrl(const QString &url)
{
    m_s.setValue("sync/serverUrl", url);
    syncChecked();
}

QString Settings::syncUsername() const
{
    return m_s.value("sync/username", QString()).toString();
}

void Settings::setSyncUsername(const QString &name)
{
    m_s.setValue("sync/username", name);
    syncChecked();
}

QString Settings::syncToken() const
{
    // 本机 ini 同级保护（红线：不入仓库、不许读取外传）
    return m_s.value("sync/token", QString()).toString();
}

void Settings::setSyncToken(const QString &token)
{
    m_s.setValue("sync/token", token);
    syncChecked();
}

qint64 Settings::syncDeviceId() const
{
    return m_s.value("sync/deviceId", 0).toLongLong();
}

void Settings::setSyncDeviceId(qint64 id)
{
    m_s.setValue("sync/deviceId", id);
    syncChecked();
}

QString Settings::syncDeviceName() const
{
    return m_s.value("sync/deviceName", QString()).toString();
}

void Settings::setSyncDeviceName(const QString &name)
{
    m_s.setValue("sync/deviceName", name);
    syncChecked();
}

QString Settings::syncCaCertPath() const
{
    return m_s.value("sync/caCertPath", QString()).toString();
}

void Settings::setSyncCaCertPath(const QString &path)
{
    m_s.setValue("sync/caCertPath", path);
    syncChecked();
}

QString Settings::syncE2eeKeyDpapi() const
{
    return m_s.value("sync/e2eeKeyDpapi", QString()).toString();
}

void Settings::setSyncE2eeKeyDpapi(const QString &blob)
{
    m_s.setValue("sync/e2eeKeyDpapi", blob);
    syncChecked();
}

} // namespace goodybox
