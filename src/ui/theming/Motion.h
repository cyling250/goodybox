#pragma once

#include <QEasingCurve>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QWidget>

#include "FluentTheme.h"

namespace goodybox::motion {

// ============================================================
// Apple 动效规范（T-146）：节奏与曲线 token，桌面端单一出处。
// 常规转场 360–550ms、交互微动 180ms；曲线：平滑减速 decel（精确复刻
// cubic-bezier(0.16,1,0.3,1)，Apple 惯用）与加速离场 exit（入场减速、
// 离场加速口径）。系统「减少动态」开启时一律直接呈现最终静态结果。
// ============================================================

// 时长 token（ms）
constexpr int kFastMs = 180;
constexpr int kBaseMs = 360;
constexpr int kSlowMs = 550;

// 平滑减速：cubic-bezier(0.16, 1, 0.3, 1) 逐点复刻（Qt BezierSpline）
inline QEasingCurve decel()
{
    QEasingCurve c(QEasingCurve::BezierSpline);
    c.addCubicBezierSegment(QPointF(0.16, 1.0), QPointF(0.3, 1.0), QPointF(1.0, 1.0));
    return c;
}

// 加速离场：cubic-bezier(0.4, 0, 1, 1)
inline QEasingCurve exitCurve()
{
    QEasingCurve c(QEasingCurve::BezierSpline);
    c.addCubicBezierSegment(QPointF(0.4, 0.0), QPointF(1.0, 1.0), QPointF(1.0, 1.0));
    return c;
}

// 系统「减少动态」（复用 fluent 的 SPI 探测口径：SPI_GETCLIENTAREAANIMATION）
inline bool reduced()
{
    return !fluent::clientAreaAnimationEnabled();
}

// 对话框/浮层入场：淡入 360ms 减速曲线，落定后摘除特效避免常驻合成开销。
// reduced 或重复 show 幂等（特效对象一次性）。仅透明度，不动窗口几何
//（Windows 顶层窗口位移可见，违背克制片）。
inline void windowIn(QWidget *w)
{
    if (!w || reduced()) return;
    auto *effect = new QGraphicsOpacityEffect(w);
    effect->setOpacity(0.0);
    w->setGraphicsEffect(effect);
    auto *anim = new QPropertyAnimation(effect, "opacity", w);
    anim->setDuration(kBaseMs);
    anim->setEasingCurve(decel());
    anim->setStartValue(0.0);
    anim->setEndValue(1.0);
    QObject::connect(anim, &QPropertyAnimation::finished, w, [w] {
        w->setGraphicsEffect(nullptr);
    });
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

// 页内容器切换：新内容淡入 360ms 减速（reduced 直达终态）。effect 落定即摘
inline void fadeIn(QWidget *w)
{
    if (!w || reduced()) return;
    auto *effect = new QGraphicsOpacityEffect(w);
    effect->setOpacity(0.0);
    w->setGraphicsEffect(effect);
    auto *anim = new QPropertyAnimation(effect, "opacity", w);
    anim->setDuration(kBaseMs);
    anim->setEasingCurve(decel());
    anim->setStartValue(0.0);
    anim->setEndValue(1.0);
    QObject::connect(anim, &QPropertyAnimation::finished, w, [w] {
        w->setGraphicsEffect(nullptr);
    });
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

} // namespace goodybox::motion
