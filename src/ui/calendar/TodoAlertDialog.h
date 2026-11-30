#pragma once

#include <QDate>
#include <QSize>
#include <QString>
#include <QTime>
#include <QWidget>

class QKeyEvent;
class QMouseEvent;

namespace poptools {

// ============================================================
// 代办提醒弹窗（T-088，2026-11-30 用户拍板"可操作弹窗"）：置顶无边框深色窗，
// 展示到期代办的时间与内容，三按钮——标记完成 / 稍后 10 分钟 / 关闭。
// 一次一条（宿主排队），稍后为运行时行为（宿主内存 snooze，不改存储）。
// 窗口不自动消失：留在原地直到用户操作（提醒的意义在于打扰）。
// ============================================================
class TodoAlertDialog : public QWidget
{
    Q_OBJECT
public:
    static constexpr QSize kDialogSize{340, 172};

    // remindLead：实际生效的提前量（>0，展示"提前 N 分钟"语义）
    TodoAlertDialog(const QDate &date, const QTime &time, const QString &text,
                    int remindLead, QWidget *parent = nullptr);

signals:
    void completed();  // 标记完成
    void snoozed();    // 稍后 10 分钟
    void dismissed();  // 关闭（不做任何事）

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    QDate m_date;
    QTime m_time;
    QString m_text;
    int m_remindLead = 0;
    // 按钮命中矩形（paintEvent 记表；次序 = 完成/稍后/关闭）
    QRect m_doneRect;
    QRect m_snoozeRect;
    QRect m_closeRect;
};

} // namespace poptools
