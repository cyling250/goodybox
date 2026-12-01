#include "HotkeyButton.h"

#include "core/hotkey/HotKeyNames.h"

#include <QEvent>
#include <QKeyEvent>

namespace poptools {

namespace {

// Qt::Key → Win32 VK：字母/数字/空格同码直取；F 键/方向键/编辑键区查表；
// 不支持的键返回 0（录入态原地等待换键）。修饰键本身（Shift/Ctrl/Alt/Win）
// 不产生 keyPress，天然等待。小键盘数字在 keyPressEvent 里按 KeypadModifier
// 单独换算（Qt6 无独立小数字键枚举）
quint32 qtKeyToVk(int key)
{
    // F1–F24：Qt::Key_F1 = 0x01000004 起，VK_F1 = 0x70 起，线性对应
    if (key >= Qt::Key_F1 && key <= Qt::Key_F24)
        return quint32(key - Qt::Key_F1 + 0x70);
    switch (key) {
    case Qt::Key_Backspace: return 0x08;
    case Qt::Key_Space:     return 0x20;
    case Qt::Key_PageUp:    return 0x21;
    case Qt::Key_PageDown:  return 0x22;
    case Qt::Key_End:       return 0x23;
    case Qt::Key_Home:      return 0x24;
    case Qt::Key_Left:      return 0x25;
    case Qt::Key_Up:        return 0x26;
    case Qt::Key_Right:     return 0x27;
    case Qt::Key_Down:      return 0x28;
    case Qt::Key_Insert:    return 0x2D;
    case Qt::Key_Delete:    return 0x2E;
    default: break;
    }
    // ASCII 同码段：0-9（0x30-0x39）、A-Z（0x41-0x5A）
    if ((key >= 0x30 && key <= 0x39) || (key >= 0x41 && key <= 0x5A))
        return quint32(key);
    return 0;
}

bool isModifierKey(int key)
{
    return key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Alt
           || key == Qt::Key_Meta || key == Qt::Key_AltGr || key == Qt::Key_NumLock;
}

} // namespace

HotkeyButton::HotkeyButton(QWidget *parent)
    : QPushButton(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::PointingHandCursor);
    setToolTip(QStringLiteral("点击修改，按下新组合即生效；Esc 取消"));
}

void HotkeyButton::setKey(quint32 vk, quint32 modifiers)
{
    m_vk = vk;
    m_mods = modifiers;
    setText(hotKeyDisplayName(m_vk, m_mods));
}

void HotkeyButton::setCapturing(bool on)
{
    m_capturing = on;
    if (on)
        setText(QStringLiteral("按下新组合，Esc 取消"));
    else
        setText(hotKeyDisplayName(m_vk, m_mods));
}

void HotkeyButton::keyPressEvent(QKeyEvent *event)
{
    if (!m_capturing) {
        QPushButton::keyPressEvent(event);
        return;
    }
    const int key = event->key();
    if (key == Qt::Key_Escape) { // 取消录入并吞键（防冒泡触发对话框 Esc 关窗）
        setCapturing(false);
        event->accept();
        return;
    }
    if (isModifierKey(key)) { // 纯修饰键：等待后续非修饰键组合
        event->accept();
        return;
    }
    const quint32 vk = (event->modifiers() & Qt::KeypadModifier)
                           && key >= Qt::Key_0 && key <= Qt::Key_9
                       ? quint32(key - Qt::Key_0 + 0x60) // 小键盘数字 → VK_NUMPAD0 段
                       : qtKeyToVk(key);
    if (vk == 0) { // 不支持的键：就地提示并保持录入态
        setText(QStringLiteral("该键不支持，换一个（Esc 取消）"));
        event->accept();
        return;
    }
    quint32 mods = 0;
    if (event->modifiers() & Qt::ControlModifier)
        mods |= 0x2;
    if (event->modifiers() & Qt::AltModifier)
        mods |= 0x1;
    if (event->modifiers() & Qt::ShiftModifier)
        mods |= 0x4;
    if (event->modifiers() & Qt::MetaModifier)
        mods |= 0x8;
    // 安全规则（对齐 Settings::validHotkeyModifiers 的防吞键口径）：裸键只允许
    // F1–F24（全局吞字母/数字等于废掉键盘），其余组合必须带修饰键
    if (mods == 0 && !(vk >= 0x70 && vk <= 0x87)) {
        setText(QStringLiteral("裸键仅支持 F1–F24，字母/数字请加修饰键"));
        event->accept();
        return;
    }
    setKey(vk, mods);
    event->accept();
    emit keyChanged(vk, mods);
}

void HotkeyButton::focusOutEvent(QFocusEvent *event)
{
    if (m_capturing)
        setCapturing(false); // 失焦自动取消（录入态不跨焦点存活）
    QPushButton::focusOutEvent(event);
}

} // namespace poptools
