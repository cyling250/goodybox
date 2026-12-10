#pragma once

#include <QColor>
#include <QFrame>
#include <QVBoxLayout>

class QLabel;

namespace goodybox {

// ============================================================
// Win11 设置卡片组件（SettingCard / SettingCardGroup）。
//
// SettingCard = "标题 + ⓘ 信息图标 | 右侧即时控件" 的设置行（T-137：原
// 标题下常驻描述小字退役，细节改为悬停 ⓘ 图标的 tooltip——信息不丢，
// 卡片回归单行密度），置于组容器内时底色透明（hover 浮现卡片悬停色）；
// 单飞使用时自身即卡片底。
// SettingCardGroup = "分组标题 + 圆角容器"，容器内卡片以 1px 分隔线相隔
// （Win11 Settings 的分组容器范式，分隔线左缩进对齐文字起点）。
//
// 样式走窗口级样式表的 objectName 规则（P-022）：#settingCard /
// #settingCardTitle / #settingCardGroup / #settingGroupTitle /
// #settingCardSeparator，色值由窗口 applyTheme 统一从 Fluent token 提供
//（见 FluentTheme.h）；ⓘ 图标色经 setInfoIconColor 随主题重设。
// ============================================================

// 设置行：标题（必填）+ 描述（可空，空则无 ⓘ 与 tooltip）+ 右侧尾随控件（可空）
class SettingCard : public QWidget
{
    Q_OBJECT
public:
    explicit SettingCard(const QString &title, const QString &desc = QString(),
                         QWidget *parent = nullptr);

    // 右侧尾随控件（组合框/开关/输入行等）；垂直居中，卡片高度随其伸展
    void setTrailingWidget(QWidget *widget);

    // ⓘ 图标色（窗口 applyTheme 对全部卡片统一重设，随主题明暗）
    void setInfoIconColor(const QColor &c);

    QLabel *titleLabel() const { return m_title; }

private:
    QLabel *m_title = nullptr;
    QLabel *m_infoIcon = nullptr; // ⓘ 图标（desc 空则不建）；tooltip 载 desc 全文
    QString m_desc;               // 描述原文（tooltip 内容源）
    QWidget *m_trailing = nullptr;
};

// 设置分组：标题在容器外，卡片收进圆角容器，卡间自动插分隔线
class SettingCardGroup : public QWidget
{
    Q_OBJECT
public:
    explicit SettingCardGroup(const QString &title, QWidget *parent = nullptr);

    void addCard(SettingCard *card); // 非首卡自动在前方插入 1px 分隔线

private:
    QFrame *m_container = nullptr;
    QVBoxLayout *m_cardsLayout = nullptr;
    int m_cardCount = 0;
};

} // namespace goodybox
