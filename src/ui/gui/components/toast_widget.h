/// @file src/ui/gui/components/toast_widget.h
/// @brief 自动消失的浮动提示条。

#pragma once

#include <QTimer>
#include <QWidget>

class QGraphicsOpacityEffect;
class QLabel;
class QPropertyAnimation;

namespace gui {

/// @brief 自动消失的提示条控件（QWidget 子类），外观由样式表中的 QLabel#toast 规则决定。
///
/// 它不独立成窗口，而是挂在调用方身上靠 move() 绝对定位，因此不参与父控件布局；
/// 位置只在 show_message() 里计算一次，父控件之后缩放不会跟随。
///
/// 典型用法：调用 show_message() 显示一句话，先淡入、停留 duration 毫秒、再淡出并隐藏，
/// 期间不需要调用方再操心任何事。
///
/// @note 透明度挂在容器上、阴影挂在文字标签上：一个控件同时只能有一个 QGraphicsEffect，
///       拆成两层才能既保留阴影又真正做淡入淡出（QWidget::setWindowOpacity 对子控件无效）。
class ToastWidget : public QWidget {
    Q_OBJECT
public:
    /// @brief 构造提示条并立即隐藏；阴影、透明度动画与单发定时器在这里一次性准备好。
    /// @param parent 父控件，同时也是本控件的定位参照系，不能为空
    explicit ToastWidget(QWidget* parent);

    /// @brief 显示一条提示，并重新开始倒计时。
    /// @param msg 提示文本，会原样显示（不自动换行，宽度由文本自然撑开）
    /// @param duration 完全显示的停留毫秒数，默认 2500；淡入 180 ms、淡出 200 ms，不计入其中
    /// @note 重复调用会停掉进行中的动画与计时，从当前透明度重新淡入，不会出现两条提示叠加。
    void show_message(const QString& msg, int duration = 2500);

    /// @brief 立即隐藏并复位：停掉计时与动画，不做淡出。
    /// @note 用于局面切换（开局、读档）时收掉上一条提示，避免它跨局面残留在屏幕上。
    void hide_now();

private:
    /// @brief 从当前透明度渐变到完全不透明；重复调用时从动画当前值接着走，不会先跳回 0。
    void fade_in();
    /// @brief 从当前透明度渐变到全透明，结束后隐藏；定时器超时时调用。
    void fade_out();

    QLabel* label_ = nullptr;  ///< 文字与背景，样式表 QLabel#toast 的命中对象
    QGraphicsOpacityEffect* opacity_effect_ =
        nullptr;                               ///< 挂在容器上的透明度效果，动画驱动它的 opacity
    QPropertyAnimation* animation_ = nullptr;  ///< 淡入/淡出共用一个动画，换方向时只改起止值
    QTimer* timer_ = nullptr;                  ///< 单发定时器：超时后开始淡出；父对象是本控件
    bool fading_out_{false};                   ///< 动画结束时据此区分“淡入完”与“该隐藏了”
};

}  // namespace gui
