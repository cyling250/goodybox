#pragma once

#include <QColor>
#include <QWidget>

class QListWidget;
class QPainter;
class QTimer;

namespace goodybox {

// ============================================================
// 弹性侧划线（T-120）：设置对话框左导航的竖直弹性指示条，与 GAH 网页侧边栏
// 同物理口径（elastic-tab-indicator v2 竖直改造，参考
// donglang.linter.top/effects/elastic-tab-indicator.md）——
//   * 上下两条 mass=1 阻尼弹簧：移动方向前沿硬弹簧（stiffness 300 / damping
//     20，约 0.58 阻尼比）先冲过头再回弹，后沿软弹簧（stiffness 90 / damping
//     17，约 0.90 阻尼比）慢半拍收拢；
//   * QTimer 帧驱动（16ms 帧 × 1/240s 子步半隐式欧拉），连点继承实时位置与
//     速度不重置；
//   * 系统「减少动态」（QStyleHints::isReducedMotion）→ 直接落位不播动画；
//   * 纯覆盖层（透明鼠标事件），出错只影响自身绘制，不碰导航交互。
// ============================================================
class ElasticNavIndicator : public QWidget
{
    Q_OBJECT
public:
    explicit ElasticNavIndicator(QListWidget *nav);

public slots:
    void followRow(int row); // 目标行（QListWidget::currentRowChanged 接线）
    void remeasure();        // 字体/DPI/尺寸变化后重测当前行

protected:
    void showEvent(QShowEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void tick(); // 一帧：子步积分 + 几何落位 + 收敛停表
    void refreshAccent(); // accent token 缓存（构造/colorSchemeChanged 时刷新）
    QRect rowBarRect(int row) const; // 行 → 指示条目标几何（视口坐标）

    QListWidget *m_nav = nullptr;
    QTimer *m_timer = nullptr;
    QColor m_accent;   // accent token 缓存（paintEvent 不再每帧重建整套 token）
    int m_barLeft = 0; // 指示条 x（行左缘恒定；followRow/remeasure 时更新）
    double m_top = 0.0;      // 当前上沿 y（视口坐标，物理量 px）
    double m_bottom = 0.0;   // 当前下沿 y
    double m_velTop = 0.0;   // 上沿速度 px/s
    double m_velBottom = 0.0;
    double m_targetTop = 0.0;
    double m_targetBottom = 0.0;
    int m_row = -1;          // 已定位行（-1 = 未初始化，首定位瞬移）
};

} // namespace goodybox
