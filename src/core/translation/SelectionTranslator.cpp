#include "SelectionTranslator.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace goodybox {

namespace {
// 轮询上限拍数：100ms 间隔 × 25 拍 ≈ 2.5s 总超时（决策函数与调用方门控共用，
// 原实现字面量 25 抽出，R3-3 T3）
constexpr int kPollTimeoutTicks = 25;
} // namespace

SelectionTranslator::SelectionTranslator(QObject *parent)
    : QObject(parent)
{
    m_pollTimer.setInterval(100);
    connect(&m_pollTimer, &QTimer::timeout, this, &SelectionTranslator::onPollTick);
}

// 轮询决策（onPollTick 抽纯，R3-3 T3，单测直测）：分支优先级与阈值同原内联
// 实现——超时最先；未变化拍第 6 拍重发（原实现 m_pollCount == 6 精确相等）；
// 已变化拍空文本继续等、有文本完成
SelectionTranslator::PollDecision SelectionTranslator::decidePoll(int pollCount,
                                                                  bool seqChanged,
                                                                  bool textEmpty)
{
    if (pollCount >= kPollTimeoutTicks) // 总超时约 2.5s
        return PollDecision::Timeout;

    if (!seqChanged) {
        // 剪贴板未变化：约 600ms 时重发一次 Ctrl+C（首次注入可能未被目标应用处理）
        return pollCount == 6 ? PollDecision::Resend : PollDecision::Continue;
    }

    // 剪贴板已变化：空文本（图片/清空）继续等待到超时，有文本完成
    return textEmpty ? PollDecision::Continue : PollDecision::Finish;
}

void SelectionTranslator::trigger()
{
#ifdef Q_OS_WIN
    // 记录复制前的剪贴板序列号，用于判断复制是否生效
    m_beforeSeq = GetClipboardSequenceNumber();
#else
    m_beforeSeq = 0;
#endif
    m_pollCount = 0;

    // 模拟 Ctrl+C 复制选中文本到剪贴板
    simulateCtrlC();

    // 轮询剪贴板序列号变化（比 Qt dataChanged 更直接，不受缓存影响）
    m_pollTimer.start();
}

void SelectionTranslator::onPollTick()
{
    // 决策抽纯（R3-3 T3）：三输入交 decidePoll 判定，本函数只执行副作用。
    // 剪贴板读取保持原实现口径——超时拍与序列号未变化拍不碰剪贴板
    //（OpenClipboard 是系统调用），仅「未超时且已变化」才读取；未读取分支的
    // textEmpty 实参不被决策函数消费
    const int pollCount = ++m_pollCount;
    bool seqChanged = true; // 非 Windows：无序列号可查，同原实现走文本等待路径
#ifdef Q_OS_WIN
    seqChanged = GetClipboardSequenceNumber() != m_beforeSeq;
#endif
    QString text;
    if (pollCount < kPollTimeoutTicks && seqChanged)
        text = readClipboardText(); // 序列号已变化才读（可能是图片/清空）
    const bool textEmpty = text.trimmed().isEmpty();

    switch (decidePoll(pollCount, seqChanged, textEmpty))
    {
    case PollDecision::Timeout:
        fail();
        break;
    case PollDecision::Resend:
        simulateCtrlC();
        break;
    case PollDecision::Finish:
        finish(text);
        break;
    case PollDecision::Continue:
        break;
    }
}

void SelectionTranslator::finish(const QString &text)
{
    m_pollTimer.stop();
    emit textAcquired(text);
}

void SelectionTranslator::fail()
{
    m_pollTimer.stop();
    emit errorOccurred(QStringLiteral("未获取到选中文本"));
}

QString SelectionTranslator::readClipboardText() const
{
    QString text;
#ifdef Q_OS_WIN
    if (!OpenClipboard(nullptr))
        return text;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t *data = static_cast<const wchar_t *>(GlobalLock(h));
        if (data) {
            // 畸形剪贴板数据可能不含 NUL 结尾，fromWCharArray 无界读取会越界
            //（R3 #27）：以 GlobalSize 为字节上限找 NUL，找不到即按上限截断
            const SIZE_T maxChars = GlobalSize(h) / sizeof(wchar_t);
            int len = 0;
            while (size_t(len) < maxChars && data[len] != L'\0')
                ++len;
            text = QString::fromWCharArray(data, len);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
#endif
    return text;
}

void SelectionTranslator::simulateCtrlC()
{
#ifdef Q_OS_WIN
    // T-062 修复: 热键（如 Ctrl+Alt+Shift+X）触发瞬间用户仍物理按住 Alt/Shift/Win，
    // 直接注入 Ctrl+C 会被合成 Ctrl+Alt+Shift+C——多数应用未绑定该组合，剪贴板
    // 序列号不变，600ms 重发同样污染，最终 2.5s 超时报"未获取到选中文本"，
    // 表现为划词翻译时灵时不灵（P-046 修饰键残留教训在功能侧的落点）。
    // 处置：先对物理按住的修饰键注入 KEYEVENTF_KEYUP 再发 Ctrl+C。
    // 不回按（不恢复 keydown）：① 用户松手在即，回按与物理节奏不符；② 回按会
    // 在 Ctrl+C 之后向目标应用二次注入 Alt/Shift 按下——部分应用对 Alt 单独
    // 松开做菜单激活、Shift 按下改变后续输入语义，反而制造二次响应。
    // 物理按住期间 injected keyup 会被后续真实事件覆盖，且用户再松开时的
    // 真实 keyup 对已处于抬起状态的键无副作用
    INPUT inputs[9] = {}; // 至多 4 个修饰键 keyup + Ctrl/C 各按下抬起 4 个
    int n = 0;
    auto pushKeyup = [&inputs, &n](WORD vk) {
        inputs[n].type = INPUT_KEYBOARD;
        inputs[n].ki.wVk = vk;
        inputs[n].ki.dwFlags = KEYEVENTF_KEYUP;
        ++n;
    };
    if (GetAsyncKeyState(VK_MENU) & 0x8000)
        pushKeyup(VK_MENU);
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000)
        pushKeyup(VK_SHIFT);
    // Win 键分左右两码，各自检测各自 keyup（未按下的那侧注入 keyup 无害）
    if (GetAsyncKeyState(VK_LWIN) & 0x8000)
        pushKeyup(VK_LWIN);
    if (GetAsyncKeyState(VK_RWIN) & 0x8000)
        pushKeyup(VK_RWIN);

    // Ctrl key down（Ctrl 本身是期望组合的一部分，无需先抬起）
    inputs[n].type = INPUT_KEYBOARD;
    inputs[n].ki.wVk = VK_CONTROL;
    ++n;

    // C key down
    inputs[n].type = INPUT_KEYBOARD;
    inputs[n].ki.wVk = 'C';
    ++n;

    // C key up
    inputs[n].type = INPUT_KEYBOARD;
    inputs[n].ki.wVk = 'C';
    inputs[n].ki.dwFlags = KEYEVENTF_KEYUP;
    ++n;

    // Ctrl key up
    inputs[n].type = INPUT_KEYBOARD;
    inputs[n].ki.wVk = VK_CONTROL;
    inputs[n].ki.dwFlags = KEYEVENTF_KEYUP;
    ++n;

    SendInput(n, inputs, sizeof(INPUT));
#else
    // 非 Windows 平台暂不支持
#endif
}

} // namespace goodybox
