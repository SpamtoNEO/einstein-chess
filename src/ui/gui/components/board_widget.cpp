/// @file src/ui/gui/components/board_widget.cpp
/// @brief 共用一套棋盘几何，把局面画到格子里，也把鼠标点击换回行列。

#include "board_widget.h"

#include <QFont>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cstddef>

#include "theme.h"

namespace gui {

namespace {

constexpr int kSide = static_cast<int>(core::Board::kSize);
constexpr int kFrame = 10;

struct BoardGeometry {
    int cell_size;
    QRect grid;

    // Pos.x 是行号，Pos.y 是列号，屏幕横坐标取列号。
    QRect cell(core::Pos pos) const {
        return {grid.left() + static_cast<int>(pos.y) * cell_size,
                grid.top() + static_cast<int>(pos.x) * cell_size, cell_size, cell_size};
    }
};

// 只把整格覆盖到的像素算进棋盘，边框和整除余数都不能接受点击。
BoardGeometry compute_geometry(const QRect& area) {
    const int cell_size = std::min(area.width(), area.height()) / kSide;
    const int span = cell_size * kSide;
    return {cell_size,
            {area.left() + (area.width() - span) / 2, area.top() + (area.height() - span) / 2, span,
             span}};
}

void draw_board(QPainter& painter, const BoardGeometry& board, const QPixmap& cloth) {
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
    painter.drawTiledPixmap(grid, cloth);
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

void draw_piece(QPainter& painter, const QRect& cell, const core::Piece& piece,
                const QPixmap& pieces) {
    const int size = cell.width();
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
enum class Mark { Selectable, Selected, Capture };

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
    const auto geometry = compute_geometry(contentsRect());
    draw_board(painter, geometry, cloth_);

    // 直接把原图压到一格会丢失细边的高光。按实际屏幕像素平滑缩放，格宽不变时复用。
    const int pixels = qRound(geometry.cell_size * devicePixelRatioF());
    if (scaled_pieces_.height() != pixels) {
        scaled_pieces_ = pieces_.scaledToHeight(pixels, Qt::SmoothTransformation);
    }
    QFont font = painter.font();
    font.setBold(true);
    font.setPixelSize(geometry.cell_size * 43 / 100);
    painter.setFont(font);
    for (std::size_t row = 0; row < core::Board::kSize; ++row) {
        for (std::size_t col = 0; col < core::Board::kSize; ++col) {
            const core::Pos pos{row, col};
            const auto& piece = current_state_.board.at(pos);
            if (piece.side != core::Side::None) {
                draw_piece(painter, geometry.cell(pos), piece, scaled_pieces_);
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
    const auto geometry = compute_geometry(contentsRect());
    if (!geometry.grid.contains(event->pos())) {
        return;
    }
    const auto local = event->pos() - geometry.grid.topLeft();
    emit cell_clicked({static_cast<std::size_t>(local.y() / geometry.cell_size),
                       static_cast<std::size_t>(local.x() / geometry.cell_size)});
}

}  // namespace gui
