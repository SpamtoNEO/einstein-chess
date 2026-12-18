/// @file src/ui/gui/components/dice_widget.cpp
/// @brief 从两排三列的图集中取出本回合的骰面。

#include "dice_widget.h"

#include <QPainter>
#include <algorithm>

#include "core/dice.h"
#include "theme.h"

namespace gui {

DiceWidget::DiceWidget(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("diceTray"));
    setAttribute(Qt::WA_StyledBackground);
    setFixedHeight(156);
}

void DiceWidget::set_dice(std::optional<int> dice) {
    current_dice_ = dice;
    update();
}

void DiceWidget::paintEvent(QPaintEvent*) {
    if (!current_dice_) {
        return;
    }

    QPainter painter(this);
    if (*current_dice_ < 1 || *current_dice_ > core::kDiceFaceCount) {
        painter.setPen(theme::color(theme::kTextHi));
        auto font = painter.font();
        font.setPixelSize(40);
        painter.setFont(font);
        painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("?"));
        return;
    }

    const int index = *current_dice_ - 1;
    const int w = faces_.width() / 3;
    const int h = faces_.height() / 2;
    const QRect face(index % 3 * w, index / 3 * h, w, h);
    const int size = std::min(width(), height());
    const QRect target((width() - size) / 2, (height() - size) / 2, size, size);
    QRadialGradient shadow(QRectF(target).center() + QPointF(-4, 28), size * 0.5);
    shadow.setColorAt(0.4, QColor(0, 0, 0, 185));
    shadow.setColorAt(1, Qt::transparent);
    painter.fillRect(rect(), shadow);
    const int pixels = qRound(size * devicePixelRatioF());
    painter.drawPixmap(target, faces_.copy(face).scaledToWidth(pixels, Qt::SmoothTransformation));
}

}  // namespace gui
