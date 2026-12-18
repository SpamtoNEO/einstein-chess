/// @file src/ui/gui/components/result_overlay.cpp
/// @brief 对局结束后的奖杯与碎盾动画，保留终局供玩家查看。

#include "result_overlay.h"

#include <QEasingCurve>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRandomGenerator>
#include <QVBoxLayout>
#include <algorithm>

#include "core/types.h"
#include "theme.h"

namespace gui {

namespace {

// 徽章以中心为原点，用逻辑像素绘制；随窗口所在屏幕的缩放比例一起渲染。
void draw_trophy(QPainter& painter) {
    QLinearGradient gold(-35, -28, 32, 26);
    gold.setColorAt(0, theme::color(theme::kTrophyLight));
    gold.setColorAt(0.5, theme::color(theme::kAccentHover));
    gold.setColorAt(1, theme::color(theme::kAccentPress));

    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QBrush(gold), 6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    for (int sign : {-1, 1}) {
        QPainterPath handle;
        handle.moveTo(sign * 25, -25);
        handle.lineTo(sign * 41, -25);
        handle.quadTo(sign * 40, -2, sign * 17, 1);
        painter.drawPath(handle);
    }

    painter.setPen(Qt::NoPen);
    painter.setBrush(gold);
    QPainterPath cup;
    cup.moveTo(-28, -33);
    cup.lineTo(28, -33);
    cup.cubicTo(28, -5, 19, 10, 5, 13);
    cup.lineTo(5, 21);
    cup.quadTo(5, 26, 16, 28);
    cup.lineTo(-16, 28);
    cup.quadTo(-5, 26, -5, 21);
    cup.lineTo(-5, 13);
    cup.cubicTo(-19, 10, -28, -5, -28, -33);
    painter.drawPath(cup);
    painter.drawRoundedRect(QRectF(-22, 31, 44, 7), 3, 3);
    painter.setBrush(theme::color(theme::kTrophyLight));
    painter.drawRoundedRect(QRectF(-31, -37, 62, 6), 3, 3);

    painter.setBrush(theme::color(theme::kBg2));
    painter.drawPolygon(QPolygonF{{0, -26},
                                  {4, -18},
                                  {13, -17},
                                  {6, -10},
                                  {8, -1},
                                  {0, -5},
                                  {-8, -1},
                                  {-6, -10},
                                  {-13, -17},
                                  {-4, -18}});
}

void draw_shield(QPainter& painter, double split) {
    QLinearGradient silver(-18, -34, 24, 38);
    silver.setColorAt(0, theme::color(theme::kTextHi));
    silver.setColorAt(1, theme::color(theme::kTextLow));

    // 两半共用一条折线，向两侧分开时左半边再沿裂缝下落。
    QPainterPath crack;
    crack.moveTo(0, -40);
    crack.lineTo(-9, -1);
    crack.lineTo(7, -7);
    crack.lineTo(-3, 36);
    QPainterPath inset;
    inset.moveTo(0, -32);
    inset.lineTo(26, -22);
    inset.quadTo(26, 13, -2, 28);
    inset.quadTo(-26, 13, -26, -22);
    inset.closeSubpath();
    painter.setPen(Qt::NoPen);
    painter.setBrush(silver);
    for (int sign : {-1, 1}) {
        painter.save();
        painter.translate(sign * 5 * split, sign < 0 ? 7 * split : 0);
        painter.rotate(sign * 3 * split);
        QPainterPath half = crack;
        half.quadTo(sign * 33, 20, sign * 33, -12);
        half.lineTo(sign * 33, -27);
        half.closeSubpath();
        painter.drawPath(half);
        painter.setBrush(theme::color(sign < 0 ? theme::kTextLow : theme::kCellLight));
        painter.setClipPath(half);
        painter.drawPath(inset);
        painter.restore();
    }
}

// 每帧用同一种子还原纸片的初速度，位置只取决于动画进度，不消耗对局的随机数。
void draw_confetti(QPainter& painter, double t) {
    if (t <= 0 || t >= 1) {
        return;
    }
    QRandomGenerator burst(1);
    painter.setPen(Qt::NoPen);
    painter.setOpacity(std::min(1.0, (1 - t) * 4));
    for (int i = 0; i < 32; ++i) {
        const int side = i % 2 == 0 ? -1 : 1;
        const double x = side * (39 + burst.bounded(145, 400) * t);
        const double y = -12 - burst.bounded(180, 630) * t + 540 * t * t;
        painter.save();
        painter.translate(x, y);
        painter.rotate(burst.bounded(180) + side * t * 310);
        painter.setBrush(theme::color(i % 3 == 0 ? theme::kTextHi : theme::kAccentHover));
        painter.drawRoundedRect(QRectF(-2, -4, 4, burst.bounded(5, 12)), 1, 1);
        painter.restore();
    }
}

}  // namespace

ResultOverlay::ResultOverlay(QWidget* parent) : QWidget(parent), animation_(this) {
    hide();
    auto* layout = new QVBoxLayout(this);
    card_ = new QWidget(this);
    card_->setObjectName("resultCard");
    layout->addWidget(card_, 0, Qt::AlignCenter);

    auto* body = new QVBoxLayout(card_);
    body->setContentsMargins(28, 136, 28, 26);
    body->setSpacing(6);
    title_ = new QLabel(card_);
    title_->setObjectName("resultTitle");
    title_->setAlignment(Qt::AlignCenter);
    reason_ = new QLabel(card_);
    reason_->setObjectName("resultReason");
    reason_->setAlignment(Qt::AlignCenter);
    body->addWidget(title_);
    body->addWidget(reason_);
    body->addSpacing(18);

    auto* actions = new QHBoxLayout();
    actions->setSpacing(12);
    exit_ = new QPushButton(QStringLiteral("返回主页"), card_);
    review_ = new QPushButton(QStringLiteral("查看棋盘"), card_);
    theme::set_variant(review_, QStringLiteral("primary"));
    for (auto* button : {exit_, review_}) {
        button->setMinimumSize(144, 44);
        actions->addWidget(button, 1);
    }
    body->addLayout(actions);
    connect(exit_, &QPushButton::clicked, this, &ResultOverlay::exit_requested);
    connect(review_, &QPushButton::clicked, this, &QWidget::hide);

    // 开头留出最后一手的展示时间。淡入、徽章和纸片共用一条时间线，关闭时一起停止。
    auto* fade = new QGraphicsOpacityEffect(this);
    fade->setOpacity(0.0);
    setGraphicsEffect(fade);
    animation_.setDuration(1400);
    animation_.setStartValue(0.0);
    animation_.setKeyValueAt(0.15, 0.0);
    animation_.setEndValue(1.0);
    connect(&animation_, &QVariantAnimation::valueChanged, this,
            [this, fade](const QVariant& value) {
                const double opacity = std::min(1.0, value.toDouble() * 5);
                fade->setOpacity(opacity);
                if (opacity >= 0.5) {
                    card_->setAttribute(Qt::WA_TransparentForMouseEvents, false);
                }
                update();
            });
}

void ResultOverlay::show_result(const core::GameState& state) {
    won_ = state.winner == state.player1_side;
    title_->setText(won_ ? QStringLiteral("你赢了") : QStringLiteral("你输了"));
    const QString winner = QString::fromStdString(core::side_name(state.winner));
    const auto loser = core::opposite_side(state.winner);
    reason_->setText(state.board.count_pieces(loser) == 0
                         ? QStringLiteral("%1吃掉了%2最后一枚棋子")
                               .arg(winner, QString::fromStdString(core::side_name(loser)))
                         : QStringLiteral("%1率先抵达目标角").arg(winner));

    // 最后一手的连续点击由遮罩接住，不能误按还没看见的“返回主页”。
    card_->setAttribute(Qt::WA_TransparentForMouseEvents);
    show();
    raise();
    review_->setFocus();
    animation_.start();
}

void ResultOverlay::hideEvent(QHideEvent* event) {
    // 随窗口一起最小化时继续走完动画，恢复窗口后不能停在透明的第一帧。
    if (isHidden()) {
        animation_.stop();
    }
    QWidget::hideEvent(event);
}

void ResultOverlay::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        hide();
    } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        (exit_->hasFocus() ? exit_ : review_)->click();
    } else {
        QWidget::keyPressEvent(event);
    }
}

bool ResultOverlay::focusNextPrevChild(bool next) {
    // 结算时只有两个操作。Tab 和 Shift+Tab 都要留在卡片上，避免误触背后的保存按钮。
    (review_->hasFocus() ? exit_ : review_)
        ->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
    return true;
}

void ResultOverlay::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), QColor(4, 8, 14, 164));

    const QRectF card = card_->geometry();
    const QPointF center(card.center().x(), card.top() + 76);
    QRadialGradient light(center, 180);
    light.setColorAt(0, theme::color(won_ ? theme::kTrophyGlow : theme::kBg3));
    light.setColorAt(1, theme::color(theme::kBg1));
    painter.setBrush(light);
    painter.setPen(theme::color(theme::kLine));
    painter.drawRoundedRect(card, 18, 18);

    painter.translate(center);
    const double t = animation_.currentValue().toDouble();
    const double arrival = std::min(1.0, t * 2.4);
    const double ease = QEasingCurve(QEasingCurve::OutBack).valueForProgress(arrival);
    painter.save();
    if (won_) {
        painter.translate(0, 22 * (1 - ease));
        painter.scale(ease, ease);
        draw_trophy(painter);
    } else {
        painter.translate(0, -28 * (1 - ease));
        draw_shield(painter, std::clamp((t - 0.24) * 3, 0.0, 1.0));
    }
    painter.restore();
    if (won_) {
        draw_confetti(painter, (t - 0.2) / 0.8);
    }
}

}  // namespace gui
