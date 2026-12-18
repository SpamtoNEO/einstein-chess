/// @file src/ui/gui/components/board_widget.cpp
/// @brief 共用一套棋盘几何，把局面画到格子里，也把鼠标点击换回行列。

#include "board_widget.h"

#include <QPainter>
#include <cstddef>

#include "theme.h"

namespace gui {

namespace {

void draw_target(QPainter& painter, const QRect& cell) {
    const QPointF center = QRectF(cell).center();
    const double radius = cell.width() * 0.09;
    QRadialGradient light(center, radius * 1.9);
    light.setColorAt(0, theme::color(theme::kGoldLight));
    light.setColorAt(0.5, theme::color(theme::kAccent));
    light.setColorAt(1, Qt::transparent);
    painter.fillRect(cell, light);
    painter.setPen(QPen(theme::color(theme::kGoldLight), 1.5));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(center, radius, radius);
}

}  // namespace

BoardWidget::BoardWidget(QWidget* parent) : QWidget(parent) {
    constexpr int kFrame = BoardGeometry::kFrame;
    setContentsMargins(kFrame, kFrame, kFrame, kFrame);
    setMinimumSize(400 + 2 * kFrame, 400 + 2 * kFrame);
}

void BoardWidget::update_state(const core::GameState& state, std::optional<core::Pos> selected_pos,
                               const std::vector<core::Pos>& selectable_pieces,
                               const std::vector<core::Pos>& reachable_targets) {
    // 整份覆盖式更新：不与旧值做差异比较，四个输入无条件替换，调用方不必关心历史状态。
    current_state_ = state;
    selected_pos_ = selected_pos;
    selectable_pieces_ = selectable_pieces;
    reachable_targets_ = reachable_targets;
    // update() 只是登记一次重绘请求，同一事件循环内的多次调用会被合并成一次 paintEvent。
    update();
}

void BoardWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const BoardGeometry geometry(contentsRect());
    art_.draw_board(painter, geometry);
    for (std::size_t row = 0; row < core::Board::kSize; ++row) {
        for (std::size_t col = 0; col < core::Board::kSize; ++col) {
            const core::Pos pos{row, col};
            const auto& piece = current_state_.board.at(pos);
            if (piece.side != core::Side::None) {
                art_.draw_piece(painter, geometry.cell(pos), piece);
            }
        }
    }
    for (const auto& pos : selectable_pieces_) {
        draw_ring(painter, geometry.cell(pos), Mark::Selectable);
    }
    for (const auto& pos : reachable_targets_) {
        if (current_state_.board.at(pos).side == core::Side::None) {
            draw_target(painter, geometry.cell(pos));
        } else {
            draw_ring(painter, geometry.cell(pos), Mark::Capture);
        }
    }
    if (selected_pos_) {
        draw_ring(painter, geometry.cell(*selected_pos_), Mark::Selected);
    }
}

void BoardWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    if (const auto pos = BoardGeometry(contentsRect()).position(event->pos())) {
        emit cell_clicked(*pos);
    }
}

}  // namespace gui
