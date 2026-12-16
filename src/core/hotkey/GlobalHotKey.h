#pragma once

#include <QObject>
#include <QAbstractNativeEventFilter>
#include <QHash>
#include <QVector>

namespace goodybox {

// ---- 抽纯决策（D3 测试保护网）：注册入参归一、本进程冲突判定、优先级钩子
// ---- 的修饰键实时态匹配与自动重复识别。Win32 注册/钩子本体不在测试范围
// ----（维持人工口径）；类方法委托调用，行为与调用点零变化。用例见
// ---- tests/domain_settings.cpp

// 注册侧修饰键归一：仅注册入参追加 MOD_NOREPEAT(0x4000)（按住不放不重发
// WM_HOTKEY）；Entry 仍存原始组合——本进程冲突检测的相等比较与
// hotKeyDisplayName 文案（按 0x1/0x2/0x4/0x8 取位）均不受影响
inline quint32 hotkeyRegisterModifiers(quint32 modifiers)
{
    constexpr quint32 kModNoRepeat = 0x4000; // MOD_NOREPEAT（Win7+，GlobalHotKey.cpp 同值）
    return modifiers | kModNoRepeat;
}

// R5-D2 本进程冲突判定（抽纯）：既有绑定快照中存在「不同 id、已注册、
// vk 与修饰键全等」的条目 → 冲突——Windows 对同组合全局去重（含本进程），
// 第二次注册必败，文案应指向内部快捷键而非外部程序
struct HotKeyBinding
{
    int id = 0;
    quint32 vk = 0;
    quint32 modifiers = 0;
    bool registered = false;
};
bool hotkeyInProcessConflict(const QVector<HotKeyBinding> &bindings,
                             int requestId, quint32 vk, quint32 modifiers);

// 优先级钩子门槛（T-097）：修饰键实时态与注册要求【严格相等】——要求的
// 必须在场，没要求的必须不在场（Shift+F1 不得命中裸 F1）。win 参数为
// LWIN/RWIN 的合并实时态；位含义 0x1=Shift 0x2=Ctrl 0x4=Alt 0x8=Win
inline bool hotkeyModifiersLiveMatch(quint32 required, bool shift, bool ctrl,
                                     bool alt, bool win)
{
    if (((required & 0x1) != 0) != shift)
        return false;
    if (((required & 0x2) != 0) != ctrl)
        return false;
    if (((required & 0x4) != 0) != alt)
        return false;
    if (((required & 0x8) != 0) != win)
        return false;
    return true;
}

// 优先级钩子重复识别：已吞过 down（held）且距上次吞键 <2s 判为按住不放的
// 自动重复——正常重复毫秒级；2s 宽限兼顾钩子漏掉 up 后的陈旧 held（视为
// 新按触发，避免热键从此哑死）。tick 差按无符号回绕语义计算
inline bool hotkeyPriorityAutoRepeat(bool held, quint32 lastDownTick, quint32 downTick)
{
    return held && quint32(downTick - lastDownTick) < 2000;
}

// ============================================================
// Windows 全局热键封装
//
// 用法：
//   GlobalHotKey hotkey;
//   hotkey.registerKey(0x70 /* VK_F1 */, CaptureHotKeyId);
//   connect(&hotkey, &GlobalHotKey::activated, this, [](int id){ ... });
//
// 基于 RegisterHotKey / UnregisterHotKey（user32.lib）。
//
// 优先级：本类注册的全部热键（含组合键，T-097 批注起从仅裸键放开——用户
// 指示非系统级热键一律顶到用户态最高优先级）额外挂一层本进程
// WH_KEYBOARD_LL 低级钩子——vk 命中且修饰键实时态与注册要求严格相等即吞键
// 并排队触发，压过其他软件的低级钩子/加速键（如把 F1 绑成"帮助"的软件），
// 达到用户态最高优先级；系统级保留键（Win+L 等）在钩子之前由系统处置，
// 天然不抢。钩子被系统摘除或安装失败时自动退回纯 RegisterHotKey 语义。
// 注册成功判定以"任一机制可用"为准。机理与红线2豁免说明见 GlobalHotKey.cpp
// 文件头注释块。
// ============================================================
class GlobalHotKey : public QObject, public QAbstractNativeEventFilter
{
    Q_OBJECT
public:
    explicit GlobalHotKey(QObject *parent = nullptr);
    ~GlobalHotKey() override;

    // 注册全局热键（vk 为虚拟键码，modifiers 为 MOD_ALT/MOD_CONTROL 等组合，默认 0 无修饰键）
    // 成功返回 true；重复注册返回 false
    bool registerKey(quint32 vk, int id, quint32 modifiers = 0);
    // 重绑热键（T-097 设置页改键）：注销旧绑定 → 注册新组合；新组合注册失败
    // （含与 GoodyBox 内其他快捷键/其他程序冲突）时自动回滚旧键位并返回 false，
    // 失败原因经 lastError() 取得
    bool rebindKey(int id, quint32 vk, quint32 modifiers = 0);
    // 注销指定 id 的热键
    void unregisterKey(int id);
    // 指定 id 是否已注册
    bool isRegistered(int id) const;
    // 最近一次注册失败的原因（"与 GoodyBox 内其他快捷键冲突" / "已被其他程序占用" /
    // "该热键已在本类注册" / Win32 错误码），注册成功后清空
    QString lastError() const { return m_lastError; }

signals:
    // 热键被按下（id 与 registerKey 传入的一致）
    void activated(int id);

protected:
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;

private:
    struct Entry {
        quint32 vk = 0;
        quint32 modifiers = 0;
        bool registered = false;
    };
    QHash<int, Entry> m_keys;
    QString m_lastError;
};

} // namespace goodybox
