/// @file src/ui/gui/components/toast_widget.h
/// @brief 自动消失的浮动提示条。

#pragma once

#include <QTimer>
#include <QWidget>

class QGraphicsOpacityEffect;
class QLabel;
class QPropertyAnimation;

namespace gui {

/// @brief 相对父控件定位的提示条，同时只显示一条消息。
class ToastWidget : public QWidget {
    Q_OBJECT
public:
    /// @brief 创建隐藏的提示条。
    /// @param parent 父控件，同时也是本控件的定位参照系，不能为空
    explicit ToastWidget(QWidget* parent);

    /// @brief 从当前透明度淡入新消息，替换旧消息并重新计时。
    /// @param msg 过长时右侧省略，悬停可看全文。
    /// @param duration 从显示到开始淡出的毫秒数，包含淡入时间。
    void show_message(const QString& msg, int duration = 2500);

    /// @brief 停止计时和动画，立即隐藏，避免换局后残留旧提示。
    void hide_now();

private:
    void fade_in();
    void fade_out();

    QLabel* label_ = nullptr;
    QGraphicsOpacityEffect* opacity_effect_ = nullptr;
    QPropertyAnimation* animation_ = nullptr;
    QTimer* timer_ = nullptr;
    bool fading_out_{false};  ///< 共用动画结束时，只有淡出需要隐藏控件。
};

}  // namespace gui
