#pragma once

#include <QWidget>

class QLineEdit;

namespace goodybox {

// ============================================================
// 手动指令卡（T-108 M2，事件源①；TranslateCard 同型的全局单例小卡）：
// 无边框置顶单行输入——Enter 提交（submitAgentEvent 入收件表），Esc 收起。
// 提交回执由模块经托盘气泡给（卡片只管输入面）。
// ============================================================
class ManualCommandCard : public QWidget
{
    Q_OBJECT
public:
    explicit ManualCommandCard();

    void popup(); // 居中显示 + 前置 + 输入聚焦（隐藏态唤起）
    void dismiss();

signals:
    void submitted(const QString &text);

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;
    void changeEvent(QEvent *event) override; // 失焦即收
    void paintEvent(QPaintEvent *event) override;

private:
    QLineEdit *m_edit = nullptr;
};

} // namespace goodybox
