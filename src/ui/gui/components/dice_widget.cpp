/// @file src/ui/gui/components/dice_widget.cpp
/// @brief 画骰身、投影与 1~6 的点阵。
///
/// 骰面取控件短边减去 20 像素后居中，面板把它拉成什么比例都不会变形；
/// 点阵由“圆心 + 相对中心的位移 offset”组合而成，半径 r 与 offset 都以
/// 骰面边长 size 为基准，随控件缩放等比变化。

#include "dice_widget.h"

#include <QFont>
#include <QPainter>
#include <QString>
#include <algorithm>
#include <optional>

#include "theme.h"

namespace gui {

DiceWidget::DiceWidget(QWidget* parent) : QWidget(parent) {
    // 下限定 100：最小尺寸下六个点仍能分辨；上限 150：防止布局把它拉成一大块空白。
    setMinimumSize(100, 100);
    setMaximumSize(150, 150);
}

void DiceWidget::set_dice(std::optional<int> dice) {
    // 只缓存点数并请求重绘；update() 是异步合并的，同一事件循环内多次调用只会真正重绘一次。
    current_dice_ = dice;
    update();
}

void DiceWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // 短边减 20 像素后按差值居中，保证圆角与投影不会顶到控件边框。
    const int size = std::min(width(), height()) - 20;
    if (size <= 0) {
        return;
    }
    const QRect dice_rect((width() - size) / 2, (height() - size) / 2, size, size);
    const int radius = size / 6;

    // 没有点数时画一个虚线占位框：右侧面板不会出现一块莫名其妙的空白，
    // 玩家也能看出“这里是一颗还没掷的骰子”，而不是控件坏了。
    // 只描边不填充，面板底色直接透出来，不会读成一颗“已经掷出的骰子”。
    if (!current_dice_.has_value()) {
        painter.setPen(QPen(theme::color(theme::kPlaceholderLine), 2, Qt::DashLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(dice_rect, radius, radius);

        QFont placeholder_font = painter.font();
        placeholder_font.setPixelSize(size / 3);
        placeholder_font.setBold(true);
        painter.setFont(placeholder_font);
        painter.setPen(theme::color(theme::kTextLow));
        painter.drawText(dice_rect, Qt::AlignCenter, QStringLiteral("?"));
        return;
    }

    int dice_val = *current_dice_;

    // 先画向下偏移 3 像素的半透明黑影，再让骰身把它盖住，得到「浮起」的立体感。
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 70));
    painter.drawRoundedRect(dice_rect.translated(0, 3), radius, radius);

    // 浅色骰身配深色描边；骰点用近黑的深蓝灰而不是红色，
    // 避免“红点”被误读成红方阵营。
    painter.setPen(QPen(theme::color(theme::kLine), 2));
    painter.setBrush(theme::color(theme::kDiceFace));
    painter.drawRoundedRect(dice_rect, radius, radius);

    // 画点之前改用无边框画刷，否则每个点都会带一圈描边。
    painter.setPen(Qt::NoPen);
    painter.setBrush(theme::color(theme::kBg1));

    // 点阵几何：r 是点的半径（size/10），offset 是点中心到骰面中心的横纵位移（size/4）。
    // 所有点数都用 (-offset, 0, +offset) 的组合表达：1 点在正中，2、3 沿主对角线，
    // 4、5、6 占四角，6 点再补上中间一列——即常见骰子的 6 点排布。
    int r = size / 10;
    int cx = dice_rect.center().x();
    int cy = dice_rect.center().y();
    int offset = size / 4;

    // dx/dy 的正负号直接表示方向：负为左上，正为右下。
    const auto draw_dot = [&](int dx, int dy) {
        painter.drawEllipse(QPoint(cx + dx, cy + dy), r, r);
    };

    // 注意：合法点数只会是 1~6；default 不是“没有骰子”，而是数据异常。
    // 这里画一个红色问号，避免非法值看起来和“本回合还没掷骰”完全一样。
    switch (dice_val) {
        case 1:
            draw_dot(0, 0);
            break;
        case 2:
            draw_dot(-offset, -offset);
            draw_dot(offset, offset);
            break;
        case 3:
            draw_dot(-offset, -offset);
            draw_dot(0, 0);
            draw_dot(offset, offset);
            break;
        case 4:
            draw_dot(-offset, -offset);
            draw_dot(offset, -offset);
            draw_dot(-offset, offset);
            draw_dot(offset, offset);
            break;
        case 5:
            draw_dot(-offset, -offset);
            draw_dot(offset, -offset);
            draw_dot(0, 0);
            draw_dot(-offset, offset);
            draw_dot(offset, offset);
            break;
        case 6:
            draw_dot(-offset, -offset);
            draw_dot(offset, -offset);
            draw_dot(-offset, 0);
            draw_dot(offset, 0);
            draw_dot(-offset, offset);
            draw_dot(offset, offset);
            break;
        default:
            // 问号用与骰点相同的颜色，视觉上仍属于“骰子”而不是独立浮层。
            painter.setPen(theme::color(theme::kBg1));
            QFont font = painter.font();
            font.setBold(true);
            font.setPixelSize(size / 2);
            painter.setFont(font);
            painter.drawText(dice_rect, Qt::AlignCenter, QStringLiteral("?"));
            break;
    }
}

}  // namespace gui
