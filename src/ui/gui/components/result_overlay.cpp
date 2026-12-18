/// @file src/ui/gui/components/result_overlay.cpp
/// @brief 对局结束后的奖杯与碎盾动画，保留终局供玩家查看。

#include "result_overlay.h"

#include <QEasingCurve>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QRandomGenerator>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "core/types.h"
#include "theme.h"

namespace gui {

namespace {

constexpr int kBoardHoldMs = 210;
constexpr int kBurstStartMs = 240;
constexpr int kFlightMs = 1800;
constexpr int kTrophySize = 142;

// 奖杯和盾牌各占图集的一半。用同一条折线裁出两块盾牌，裂开前能完整拼合。
void draw_shield(QPainter& painter, const QPixmap& shield, double split) {
    constexpr int kHalf = 54;
    const QRect target(-kHalf, -kHalf, 2 * kHalf, 2 * kHalf);
    for (int side : {-1, 1}) {
        painter.save();
        painter.translate(side * 5 * split, side < 0 ? 7 * split : 0);
        painter.rotate(side * 3 * split);
        const int edge = side * kHalf;
        painter.setClipRegion(QRegion(
            QPolygon{{0, -kHalf}, {-9, -1}, {7, -7}, {-3, kHalf}, {edge, kHalf}, {edge, -kHalf}}));
        painter.drawPixmap(target, shield);
        painter.restore();
    }
}

// 从初速度算到指定时刻。步长上限与屏幕刷新率无关，掉帧也不会改变轨迹。
QPointF flight_offset(QPointF velocity, double spin, double seconds) {
    constexpr double kStep = 1.0 / 120.0;
    constexpr double kGravity = 1250.0;  // 逻辑像素 / 秒²，屏幕向下为正
    // 两个系数都合并了空气密度、阻力系数、面积和质量，单位为逻辑像素的倒数。
    constexpr double kEdgeDrag = 0.0015;
    constexpr double kFaceDrag = 0.0105;
    QPointF offset;
    for (double t = 0; t < seconds; t += kStep) {
        const double dt = std::min(kStep, seconds - t);
        // 阻力方向与速度相反，大小随速率平方增长。用翻转角近似迎风面积，侧边也有少量阻力。
        const double face = std::abs(std::cos(spin * t));
        const double speed = std::hypot(velocity.x(), velocity.y());
        const double drag_factor = kEdgeDrag + (kFaceDrag - kEdgeDrag) * face;
        const QPointF drag = -velocity * (drag_factor * speed);
        const QPointF acceleration = QPointF(0, kGravity) + drag;
        offset += (velocity + acceleration * (dt / 2)) * dt;
        velocity += acceleration * dt;
    }
    return offset;
}

void draw_confetti(QPainter& painter, int elapsed_ms) {
    if (elapsed_ms <= 0 || elapsed_ms >= kFlightMs) {
        return;
    }
    // 每帧用同一种子还原发射参数，不消耗对局的随机数。
    constexpr double kLaunchScale = 0.5;
    const double seconds = elapsed_ms / 1000.0;
    QRandomGenerator burst(1);
    painter.setPen(Qt::NoPen);
    painter.setOpacity(std::min(1.0, (kFlightMs - elapsed_ms) / 400.0));
    for (int i = 0; i < 36; ++i) {
        const int side = i % 2 == 0 ? -1 : 1;
        const double vx = side * burst.bounded(270, 960) * kLaunchScale;
        const double vy = -burst.bounded(480, 1260) * kLaunchScale;
        const double spin = burst.bounded(6, 16);
        const double width = 5 * std::abs(std::cos(spin * seconds));
        const int length = burst.bounded(6, 13);
        painter.save();
        painter.translate(QPointF(side * 40, -12) + flight_offset({vx, vy}, spin, seconds));
        const int angle = burst.bounded(180);
        painter.rotate(angle + side * seconds * burst.bounded(140, 360));
        painter.setBrush(theme::color(i % 3 == 0 ? theme::kGoldLight : theme::kAccent));
        painter.drawRoundedRect(QRectF(-width / 2, -length / 2.0, width, length), 1, 1);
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
    body->setContentsMargins(28, 148, 28, 26);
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
    theme::set_variant(exit_, QStringLiteral("gameSecondary"));
    theme::set_variant(review_, QStringLiteral("gamePrimary"));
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

    animation_.setStartValue(0.0);
    animation_.setEndValue(1.0);
    connect(&animation_, &QVariantAnimation::valueChanged, this, [this, fade]() {
        const int age = animation_.currentTime() - kBoardHoldMs;
        const double opacity = std::clamp(age / 220.0, 0.0, 1.0);
        fade->setOpacity(opacity);
        if (opacity >= 0.5) {
            card_->setAttribute(Qt::WA_TransparentForMouseEvents, false);
        }
        update();
    });
}

void ResultOverlay::show_result(const core::GameState& state) {
    won_ = state.winner == state.player1_side;
    const QPixmap awards(QStringLiteral(":/art/awards.png"));
    const int half = awards.width() / 2;
    // 为奖杯弹出时的短暂放大留一点余量。
    const int pixels = qRound(kTrophySize * 1.15 * devicePixelRatioF());
    badge_ = awards.copy(won_ ? 0 : half, 0, half, awards.height())
                 .scaledToWidth(pixels, Qt::SmoothTransformation);
    animation_.setDuration(kBoardHoldMs + (won_ ? kBurstStartMs + kFlightMs : 900));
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
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.fillRect(rect(), QColor(4, 6, 9, 138));

    const QRectF card = card_->geometry();
    const QPointF center(card.center().x(), card.top() + 80);
    QRadialGradient light(center, 180);
    light.setColorAt(0, theme::color(won_ ? theme::kTrophyGlow : theme::kShieldGlow));
    light.setColorAt(1, theme::color(theme::kPanel));
    painter.setBrush(light);
    painter.setPen(QPen(theme::color(won_ ? theme::kGoldLight : theme::kRim), 1.5));
    painter.drawRoundedRect(card, 18, 18);

    painter.translate(center);
    const int age = animation_.currentTime() - kBoardHoldMs;
    const double arrival = std::clamp(age / 490.0, 0.0, 1.0);
    const double ease = QEasingCurve(QEasingCurve::OutBack).valueForProgress(arrival);
    painter.save();
    if (won_) {
        painter.translate(0, 22 * (1 - ease));
        painter.scale(ease, ease);
        painter.drawPixmap(QRect(-kTrophySize / 2, -kTrophySize / 2, kTrophySize, kTrophySize),
                           badge_);
    } else {
        painter.translate(0, -28 * (1 - ease));
        draw_shield(painter, badge_, std::clamp((age - 260) / 320.0, 0.0, 1.0));
    }
    painter.restore();
    if (won_) {
        draw_confetti(painter, age - kBurstStartMs);
    }
}

}  // namespace gui
