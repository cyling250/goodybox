// ============================================================
// TodoProposalDialog 实现：逐条卡片（徽章 + 内容 + 原因 + 三选裁决）。
// 配色一律 Fluent token（项目纪律：不写十六进制字面量）。
// ============================================================

#include "TodoProposalDialog.h"

#include "core/calendar/CalendarTaskStore.h"
#include "core/calendar/TodoProposal.h"
#include "core/paths/Paths.h"
#include "ui/ThemeColors.h"
#include "ui/theming/FluentTheme.h"

#include <QCloseEvent>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

namespace goodybox {

namespace {

// 徽章与摘要（action → 展示口径；done=false 时 complete 显示「重新打开」）
QString actionBadge(const TodoProposal &p)
{
    if (p.action == QLatin1String("add"))
        return QStringLiteral("新增");
    if (p.action == QLatin1String("complete"))
        return p.done ? QStringLiteral("标记完成") : QStringLiteral("重新打开");
    if (p.action == QLatin1String("delete"))
        return QStringLiteral("删除");
    return QStringLiteral("修改");
}

QString itemSummary(const TodoProposal &p)
{
    const QString date = p.date.toString(QStringLiteral("yyyy-MM-dd"));
    if (p.action == QLatin1String("add")) {
        const QString time = p.time.isEmpty() ? QStringLiteral("全天") : p.time;
        return QStringLiteral("新增待办「%1」（%2 %3）%4")
            .arg(p.title.isEmpty() ? p.text : p.title, date, time,
                 p.desc.isEmpty() ? QString() : QStringLiteral(" · %1").arg(p.desc));
    }
    const QString before =
        p.beforeTitle.isEmpty() ? p.beforeText : p.beforeTitle;
    if (p.action == QLatin1String("complete"))
        return QStringLiteral("%1「%2」（%3）")
            .arg(p.done ? QStringLiteral("标记完成") : QStringLiteral("重新打开"),
                 before, date);
    if (p.action == QLatin1String("delete"))
        return QStringLiteral("删除「%1」（%2）").arg(before, date);
    // edit：逐字段列出变化
    QStringList changes;
    if (p.hasTitle)
        changes << QStringLiteral("标题→%1").arg(p.newTitle);
    if (p.hasDesc)
        changes << QStringLiteral("简介→%1").arg(p.newDesc);
    if (p.hasTime)
        changes << QStringLiteral("时间→%1").arg(p.newTime);
    if (p.hasRemind)
        changes << QStringLiteral("提前提醒→%1 分钟").arg(p.newRemind);
    return QStringLiteral("修改「%1」（%2）：%3")
        .arg(before, date, changes.isEmpty() ? QStringLiteral("（无字段变化）")
                                             : changes.join(QStringLiteral("，")));
}

} // namespace

TodoProposalDialog::TodoProposalDialog(const QString &dataRoot,
                                       const QString &proposalDir,
                                       std::function<void(const QString &)> agentFeedback,
                                       QWidget *parent)
    : QDialog(parent)
    , m_dataRoot(dataRoot)
    , m_proposalDir(proposalDir)
    , m_agentFeedback(std::move(agentFeedback))
{
    setWindowTitle(QStringLiteral("AI 待办提案"));
    setMinimumSize(560, 420);
    setAttribute(Qt::WA_DeleteOnClose);
    setModal(false); // 非模态：用户可以先不处理（提案保留，稍后再裁决）

    const FluentTokens t = fluentTheme(uiColorSchemeDark());
    QString sheet = QStringLiteral(
        "TodoProposalDialog { background: %1; }"
        "#todoProposalTitle { color: %2; font-size: 20px; font-weight: 600; }"
        "#todoProposalHint { color: %3; font-size: 12px; }"
        "QFrame#todoCard { background: %4; border: 1px solid %5; border-radius: 8px; }"
        "#todoCardBadge { color: %6; font-weight: 600; font-size: 12px; }"
        "#todoCardSummary { color: %2; font-size: 14px; }"
        "#todoCardReason { color: %3; font-size: 12px; }"
        "#todoCardState { color: %7; font-size: 12px; }"
        "QPushButton#todoApprove { background: %6; color: %8; border: none;"
        "  border-radius: 4px; padding: 6px 16px; font-weight: 600; }"
        "QPushButton#todoApprove:hover { background: %9; }"
        "QPushButton#todoKeep { background: %10; color: %2; border: 1px solid %5;"
        "  border-radius: 4px; padding: 6px 14px; }"
        "QLineEdit#todoNote { background: %11; color: %2; border: 1px solid %12;"
        "  border-radius: 4px; padding: 5px 10px; }")
        .arg(t.bgBase, t.textPrimary, t.textTertiary, t.bgCard, t.cardStroke,
             t.accent, t.successText, t.onAccent, t.accentHover, t.ctrlBg,
             t.ctrlBg, t.ctrlBorder);
    setStyleSheet(sheet);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(8);

    auto *title = new QLabel(QStringLiteral("AI 待办提案"), this);
    title->setObjectName("todoProposalTitle");
    root->addWidget(title);

    m_summary = new QLabel(this);
    m_summary->setObjectName("todoProposalHint");
    root->addWidget(m_summary);

    // 卡片滚动区（提案条数不定，逐卡纵排）
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *cardsHost = new QWidget(scroll);
    m_cardsLayout = new QVBoxLayout(cardsHost);
    m_cardsLayout->setContentsMargins(0, 0, 6, 0);
    m_cardsLayout->setSpacing(10);
    m_cardsLayout->addStretch();
    scroll->setWidget(cardsHost);
    root->addWidget(scroll, 1);

    rebuild();
}

void TodoProposalDialog::refresh()
{
    rebuild();
}

void TodoProposalDialog::rebuild()
{
    // 清旧卡（stretch 之外的都算）
    while (m_cardsLayout->count() > 1) {
        QLayoutItem *it = m_cardsLayout->takeAt(0);
        if (it->widget())
            it->widget()->deleteLater();
        delete it;
    }
    const QVector<TodoProposal> proposals = readTodoProposals(m_proposalDir);
    m_summary->setText(proposals.isEmpty()
                           ? QStringLiteral("本批提案已全部处理。")
                           : QStringLiteral("AI 对你的待办提交了 %1 条变更提案，逐条裁决；"
                                            "「认可」立即生效，「继续保留」不作改动，"
                                            "也可填写意见让 AI 重新考虑。")
                                 .arg(proposals.size()));
    for (const TodoProposal &p : proposals) {
        auto *card = new QFrame(this);
        card->setObjectName("todoCard");
        auto *lay = new QVBoxLayout(card);
        lay->setContentsMargins(14, 10, 14, 12);
        lay->setSpacing(6);

        auto *head = new QHBoxLayout;
        head->setSpacing(8);
        auto *badge = new QLabel(actionBadge(p), card);
        badge->setObjectName("todoCardBadge");
        head->addWidget(badge);
        auto *summary = new QLabel(itemSummary(p), card);
        summary->setObjectName("todoCardSummary");
        summary->setWordWrap(true);
        head->addWidget(summary, 1);
        lay->addLayout(head);

        auto *reason = new QLabel(QStringLiteral("原因：") + p.reason, card);
        reason->setObjectName("todoCardReason");
        reason->setWordWrap(true);
        lay->addWidget(reason);

        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        auto *state = new QLabel(card);
        state->setObjectName("todoCardState");
        state->hide();

        auto *approveBtn = new QPushButton(QStringLiteral("认可"), card);
        approveBtn->setObjectName("todoApprove");
        auto *keepBtn = new QPushButton(QStringLiteral("继续保留"), card);
        keepBtn->setObjectName("todoKeep");
        auto *note = new QLineEdit(card);
        note->setObjectName("todoNote");
        note->setPlaceholderText(QStringLiteral("其他提示：告诉 AI 你的意见（选填）"));
        auto *noteBtn = new QPushButton(QStringLiteral("转达"), card);
        noteBtn->setObjectName("todoKeep");

        // 每卡裁决即锁卡（提案文件已移除，重复点击被禁用位兜底）
        const auto lock = [card, state, approveBtn, keepBtn, note,
                           noteBtn](const QString &msg) {
            approveBtn->setEnabled(false);
            keepBtn->setEnabled(false);
            note->setEnabled(false);
            noteBtn->setEnabled(false);
            state->setText(msg);
            state->show();
        };

        QObject::connect(approveBtn, &QPushButton::clicked, card, [this, card, p, lock] {
            CalendarTaskStore store = CalendarTaskStore::load();
            QString note2;
            if (applyTodoProposal(store, p, &note2)) {
                store.save();
                // touch calendar.dirty：宿主经既有 watcher 重载重绘（协议同款）
                QFile dirty(m_dataRoot + QStringLiteral("/calendar.dirty"));
                dirty.open(QIODevice::WriteOnly | QIODevice::Truncate);
                dirty.write(QByteArray::number(QDateTime::currentMSecsSinceEpoch()));
                removeTodoProposal(m_proposalDir, p.id);
                lock(QStringLiteral("✓ 已认可并生效 — ") + note2);
            } else {
                lock(QStringLiteral("✗ 执行失败 — ") + note2 +
                     QStringLiteral("（提案已作废）"));
                removeTodoProposal(m_proposalDir, p.id);
            }
            QTimer::singleShot(1500, card, [this] { rebuild(); }); // 落定后刷新计数
        });
        QObject::connect(keepBtn, &QPushButton::clicked, card, [this, card, p, lock] {
            removeTodoProposal(m_proposalDir, p.id);
            lock(QStringLiteral("已保留：未作任何改动"));
            QTimer::singleShot(1500, card, [this] { rebuild(); });
        });
        QObject::connect(noteBtn, &QPushButton::clicked, card,
                         [this, card, p, note, lock] {
                             const QString text = note->text().trimmed();
                             if (text.isEmpty())
                                 return;
                             removeTodoProposal(m_proposalDir, p.id);
                             if (m_agentFeedback) {
                                 m_agentFeedback(QStringLiteral(
                                     "用户对「%1（%2：%3）」的待办提案反馈：%4。"
                                     "该提案未执行，已按你的处理惯例保留；请结合意见重新评估。")
                                     .arg(p.action, p.date.toString(QStringLiteral("yyyy-MM-dd")),
                                          p.beforeTitle.isEmpty() ? p.title : p.beforeTitle,
                                          text));
                                 lock(QStringLiteral("已转达你的意见（提案未执行）"));
                             } else {
                                 lock(QStringLiteral("意见未送达（回注通道不可用）"));
                             }
                             QTimer::singleShot(1800, card, [this] { rebuild(); });
                         });

        actions->addWidget(approveBtn);
        actions->addWidget(keepBtn);
        actions->addWidget(note, 1);
        actions->addWidget(noteBtn);
        lay->addLayout(actions);
        lay->addWidget(state);
        state->hide();

        m_cardsLayout->insertWidget(m_cardsLayout->count() - 1, card);
    }
}

void TodoProposalDialog::closeEvent(QCloseEvent *event)
{
    // 提案不随窗口关闭丢失：留在目录里，下轮 todo-proposal.dirty 再现；
    // 冷却到期（10min）后 MainWindow 查仍有未裁决提案会补弹一次（批4）
    event->accept();
}

} // namespace goodybox
