#pragma once

#include <QDialog>
#include <QElapsedTimer>
#include <functional>

class QLabel;
class QVBoxLayout;
class QTimer;

namespace goodybox {

struct TodoProposal;

// ============================================================
// TodoProposalDialog：AI 待办提案裁决对话框（T-122，ZCode 提问式）。
// agent 的 goodybox_todo_add/complete/delete/edit 一律生成提案不落盘；
// 本对话框把待裁决提案逐条成卡（操作徽章 + 条目内容 + 原因），每条
//【认可】（apply 落盘 + touch calendar.dirty）/【继续保留】（丢弃）/
//【其他提示】（输入框：保留 + 文字回注 agent）。非模态常驻单例由
// MainWindow 持有；agent 连续提案经 MainWindow 5s 防抖聚合后展示，
// 打开期间新提案进来由 refresh() 热刷新。
// ============================================================
class TodoProposalDialog : public QDialog
{
    Q_OBJECT
public:
    // dataRoot：认可落盘后 touch calendar.dirty（宿主经既有 watcher 重载重绘）
    // proposalDir：提案目录（扫描与移除）
    // agentFeedback：用户「其他提示」文字回注 agent（走收件表投递链）
    explicit TodoProposalDialog(const QString &dataRoot, const QString &proposalDir,
                                std::function<void(const QString &)> agentFeedback,
                                QWidget *parent = nullptr);

    // 重新扫描提案目录并重建卡片（已开窗时新提案进来调；已裁决的卡片
    // 自然消失——提案文件已被移除）
    void refresh();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void rebuild();               // 依提案清单重建卡片列表
    void decide(const QString &id, int verdict, const QString &note);

    QString m_dataRoot;
    QString m_proposalDir;
    std::function<void(const QString &)> m_agentFeedback;
    QVBoxLayout *m_cardsLayout = nullptr; // 卡片容器（scroll 内）
    QLabel *m_summary = nullptr;          // 顶部计数行
};

} // namespace goodybox
