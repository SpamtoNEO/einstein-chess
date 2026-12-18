/// @file src/ui/gui/components/board_art.h
/// @brief 布阵和对局共用的坐标换算、棋盘与棋子绘制。

#pragma once

#include <QPixmap>
#include <QRect>
#include <optional>

#include "core/board.h"

class QPainter;

namespace gui {

/// @brief 在可用区域内居中排布完整方格。调用方在区域外为边框留出 kFrame。
struct BoardGeometry {
    static constexpr int kFrame = 10;

    explicit BoardGeometry(const QRect& area);

    /// @brief 取逻辑坐标对应的整格矩形。
    [[nodiscard]] QRect cell(core::Pos pos) const;

    /// @brief 从鼠标位置反查格子，边框和除不尽的余边返回空。
    [[nodiscard]] std::optional<core::Pos> position(QPoint point) const;

    int cell_size;
    QRect grid;
};

/// @brief 棋盘高亮样式。
enum class Mark { Selectable, Selected, Capture };

/// @brief 绘制可选、已选或可吃棋子的提示。
void draw_ring(QPainter& painter, const QRect& cell, Mark mark);

/// @brief 按当前屏幕像素密度缓存图集，一次重绘先画棋盘，再画各枚棋子。
class BoardArt {
public:
    void draw_board(QPainter& painter, const BoardGeometry& board);
    void draw_piece(QPainter& painter, const QRect& cell, const core::Piece& piece) const;

private:
    QPixmap pieces_{QStringLiteral(":/art/pieces.png")};
    QPixmap scaled_pieces_;
    QPixmap cloth_{QStringLiteral(":/art/cloth.png")};
};

}  // namespace gui
