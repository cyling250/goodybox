#pragma once

#include <QPushButton>

namespace goodybox {

// ============================================================
// 热键录入按钮（T-097 设置页热键卡片）。
//
// 平时显示当前组合（hotKeyDisplayName 口径）；点击进入录入态——文字变
// 提示、吞掉全部按键：Esc 取消、纯修饰键等待不放、可映射键（字母/数字/
// F 键/方向键/小键盘等，映射表见 qtKeyToVk）完成录入并发 keyChanged；
// 失焦自动取消。修饰键取 MOD_ALT=0x1/CTRL=0x2/SHIFT=0x4/WIN=0x8 组合。
// 录入失败（占用/冲突）由上层调 setKey 回显旧键位。
// ============================================================
class HotkeyButton : public QPushButton
{
    Q_OBJECT
public:
    explicit HotkeyButton(QWidget *parent = nullptr);

    void setKey(quint32 vk, quint32 modifiers); // 更新显示与内部值（不发 keyChanged）
    quint32 vk() const { return m_vk; }
    quint32 modifiers() const { return m_mods; }

signals:
    void keyChanged(quint32 vk, quint32 modifiers); // 录入完成（未持久化，上层收口）

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    void setCapturing(bool on);
    bool m_capturing = false;
    quint32 m_vk = 0;
    quint32 m_mods = 0;
};

} // namespace goodybox
