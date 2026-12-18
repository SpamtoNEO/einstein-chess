/// @file src/ui/gui/components/toast_widget.cpp
/// @brief 提示条的定位、淡入淡出与自动隐藏。

#include "toast_widget.h"

#include <QFontMetrics>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QPropertyAnimation>
#include <QVBoxLayout>

namespace gui {

namespace {

// 给阴影的模糊半径和向下偏移留出空间，避免边缘被裁掉。
constexpr int kShadowMargin = 16;
constexpr int kFadeInMs = 180;
constexpr int kFadeOutMs = 200;

}  // namespace

ToastWidget::ToastWidget(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kShadowMargin, kShadowMargin, kShadowMargin, kShadowMargin);

    label_ = new QLabel(this);
    label_->setObjectName(QStringLiteral("toast"));
    label_->setAlignment(Qt::AlignCenter);
    label_->setTextFormat(Qt::PlainText);
    layout->addWidget(label_);

    // 一个控件只能安装一个图形效果。标签绘制阴影，外层容器控制整体透明度。
    auto* shadow = new QGraphicsDropShadowEffect(this);
    shadow->setBlurRadius(12);
    shadow->setColor(QColor(0, 0, 0, 100));
    shadow->setOffset(0, 4);
    label_->setGraphicsEffect(shadow);

    opacity_effect_ = new QGraphicsOpacityEffect(this);
    opacity_effect_->setOpacity(0.0);
    setGraphicsEffect(opacity_effect_);

    animation_ = new QPropertyAnimation(opacity_effect_, "opacity", this);
    connect(animation_, &QPropertyAnimation::finished, this, [this]() {
        if (fading_out_) {
            fading_out_ = false;
            hide();
        }
    });

    // 防止子控件随父窗口首次显示，在定位前闪到左上角。
    hide();

    timer_ = new QTimer(this);
    timer_->setSingleShot(true);
    connect(timer_, &QTimer::timeout, this, &ToastWidget::fade_out);
}

void ToastWidget::show_message(const QString& msg, int duration) {
    auto shown = msg;
    if (parentWidget()) {
        label_->ensurePolished();
        const auto margins = label_->contentsMargins();
        const int width = qMax(0, parentWidget()->width() * 4 / 5 - 2 * kShadowMargin);
        label_->setMaximumWidth(width);
        const int available = qMax(0, width - margins.left() - margins.right());
        shown = label_->fontMetrics().elidedText(msg, Qt::ElideRight, available);
    }

    // 短消息让点击穿过提示条到达棋盘。只有省略了内容才接收悬停事件。
    const bool elided = shown != msg;
    setAttribute(Qt::WA_TransparentForMouseEvents, !elided);
    label_->setToolTip(elided ? msg : QString{});
    label_->setAccessibleName(msg);

    // 先替换文本，再按新消息的宽度居中。
    label_->setText(shown);
    adjustSize();

    // 纵向对齐可见文字条的上沿，扣除阴影边距。
    if (parentWidget()) {
        const int x = (parentWidget()->width() - width()) / 2;
        const int y = parentWidget()->height() * 3 / 20 - kShadowMargin;
        move(x, y);
    }

    // 首次显示从透明开始，淡出中途替换消息则沿用当前透明度。
    if (!isVisible()) {
        opacity_effect_->setOpacity(0.0);
    }
    raise();
    show();

    timer_->start(duration);
    fade_in();
}

void ToastWidget::hide_now() {
    timer_->stop();
    animation_->stop();
    fading_out_ = false;
    opacity_effect_->setOpacity(0.0);
    hide();
}

void ToastWidget::fade_in() {
    animation_->stop();
    fading_out_ = false;
    animation_->setDuration(kFadeInMs);
    animation_->setStartValue(opacity_effect_->opacity());
    animation_->setEndValue(1.0);
    animation_->start();
}

void ToastWidget::fade_out() {
    if (!isVisible()) {
        return;
    }
    fading_out_ = true;
    animation_->stop();
    animation_->setDuration(kFadeOutMs);
    animation_->setStartValue(opacity_effect_->opacity());
    animation_->setEndValue(0.0);
    animation_->start();
}

}  // namespace gui
