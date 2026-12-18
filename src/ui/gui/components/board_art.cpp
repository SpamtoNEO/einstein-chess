/// @file src/ui/gui/components/board_art.cpp
/// @brief 共用网格的正反坐标变换和绘制。

#include "board_art.h"

#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cstddef>

#include "theme.h"

namespace gui {

BoardGeometry::BoardGeometry(const QRect& area) {
    constexpr int kSide = static_cast<int>(core::Board::kSize);
    cell_size = std::min(area.width(), area.height()) / kSide;
    const int span = cell_size * kSide;
    grid = {area.left() + (area.width() - span) / 2, area.top() + (area.height() - span) / 2, span,
            span};
}

QRect BoardGeometry::cell(core::Pos pos) const {
    // Pos.x 是行号，Pos.y 是列号，屏幕横坐标取列号。
    return {grid.left() + static_cast<int>(pos.y) * cell_size,
            grid.top() + static_cast<int>(pos.x) * cell_size, cell_size, cell_size};
}

std::optional<core::Pos> BoardGeometry::position(QPoint point) const {
    if (cell_size <= 0 || !grid.contains(point)) {
        return std::nullopt;
    }
    const auto local = point - grid.topLeft();
    return core::Pos{static_cast<std::size_t>(local.y() / cell_size),
                     static_cast<std::size_t>(local.x() / cell_size)};
}

void BoardArt::draw_board(QPainter& painter, const BoardGeometry& board) {
    // 大幅缩小原图时先做平滑采样，保留棋子边缘的高光。
    const int pixels = qRound(board.cell_size * painter.device()->devicePixelRatioF());
    if (scaled_pieces_.height() != pixels) {
        scaled_pieces_ = pieces_.scaledToHeight(pixels, Qt::SmoothTransformation);
    }
    constexpr int kFrame = BoardGeometry::kFrame;
    const QRect& grid = board.grid;
    QLinearGradient rim(grid.topLeft(), grid.bottomRight());
    rim.setColorAt(0, theme::color(theme::kMetalDark));
    rim.setColorAt(0.08, theme::color(theme::kRim));
    rim.setColorAt(0.22, theme::color(theme::kMetalLight));
    rim.setColorAt(0.3, theme::color(theme::kRim));
    rim.setColorAt(0.53, theme::color(theme::kMetalDark));
    rim.setColorAt(0.78, theme::color(theme::kRim));
    rim.setColorAt(0.9, theme::color(theme::kMetalLight));
    rim.setColorAt(1, theme::color(theme::kMetalDark));
    painter.setPen(QPen(theme::color(theme::kRim), 1));
    painter.setBrush(rim);
    painter.drawRoundedRect(grid.adjusted(1 - kFrame, 1 - kFrame, kFrame - 1, kFrame - 1), 13, 13);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(0, 0, 0, 85), 2));
    painter.drawRoundedRect(grid.adjusted(-2, -2, 2, 2), 8, 8);

    // 只用图片提供纹理，交替的深浅格和分隔线始终对齐逻辑格子。
    painter.save();
    QPainterPath surface;
    surface.addRoundedRect(grid, 6, 6);
    painter.setClipPath(surface);
    painter.drawTiledPixmap(grid, cloth_);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(QPen(theme::color(theme::kGridLine), 1));
    painter.setBrush(Qt::NoBrush);
    for (std::size_t row = 0; row < core::Board::kSize; ++row) {
        for (std::size_t col = 0; col < core::Board::kSize; ++col) {
            const QRect cell = board.cell({row, col});
            painter.fillRect(cell,
                             theme::color((row + col) % 2 ? theme::kCellDark : theme::kCellLight));
            painter.drawLine(cell.topLeft(), cell.bottomLeft());
            painter.drawLine(cell.topLeft(), cell.topRight());
        }
    }
    painter.restore();
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(0, 0, 0, 180), 2));
    painter.drawPath(surface);
}

void BoardArt::draw_piece(QPainter& painter, const QRect& cell, const core::Piece& piece) const {
    const int size = cell.width();
    QFont font = painter.font();
    font.setBold(true);
    font.setPixelSize(size * 43 / 100);
    painter.setFont(font);
    const auto& pieces = scaled_pieces_;
    QRadialGradient shadow(QRectF(cell).center() + QPointF(size * 0.03, size * 0.06), size * 0.5);
    shadow.setColorAt(0.7, QColor(0, 0, 0, 190));
    shadow.setColorAt(1, Qt::transparent);
    painter.fillRect(cell, shadow);

    // 图集左红右蓝。编号由 Qt 排字，放大后保持清晰。
    const int half = pieces.width() / 2;
    const int left = piece.side == core::Side::Red ? 0 : half;
    painter.drawPixmap(cell, pieces, QRect(left, 0, half, pieces.height()));
    painter.setPen(theme::color(theme::kTextHi));
    painter.drawText(cell, Qt::AlignCenter, QString::number(piece.id));
}

// 细圈提示可选，亮圈标出已选棋子，四段短弧标在可以吃掉的棋子外。
void draw_ring(QPainter& painter, const QRect& cell, Mark mark) {
    const double inset = cell.width() * 0.045;
    const QRectF ring = QRectF(cell).adjusted(inset, inset, -inset, -inset);
    const double line = std::max(1.5, cell.width() * 0.016);
    painter.setBrush(Qt::NoBrush);
    const auto stroke = [&](const QColor& color, double width) {
        painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap));
        if (mark == Mark::Capture) {
            for (int angle = 25; angle < 360; angle += 90) {
                painter.drawArc(ring, angle * 16, 40 * 16);
            }
        } else {
            painter.drawEllipse(ring);
        }
    };
    stroke(QColor(255, 161, 28, 60), line * 5);
    stroke(theme::color(theme::kAccent), line * 2);
    if (mark != Mark::Selectable) {
        stroke(theme::color(theme::kGoldLight), line);
    }
}

}  // namespace gui
