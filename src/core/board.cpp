/// @file src/core/board.cpp
/// @brief 棋盘的构造、查询与布阵。

#include "board.h"

#include <array>
#include <cstddef>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include "types.h"

namespace core {

Board::Board() : cells_{} {
}

bool Board::is_in_bounds(const Pos& p) const noexcept {
    return p.x < kSize && p.y < kSize;
}

const Piece& Board::at(const Pos& p) const {
    if (!is_in_bounds(p)) {
        throw std::out_of_range("棋盘坐标越界: (" + std::to_string(p.x) + ", " +
                                std::to_string(p.y) + ")");
    }

    return cells_[p.x][p.y];
}

// 复用 const 版本的边界检查，避免两处逻辑漂移；对象本身非 const，转换安全。
Piece& Board::at(const Pos& p) {
    return const_cast<Piece&>(std::as_const(*this).at(p));
}

// 查询按全盘扫描：棋盘只有 kCellCount 格，不值得维护额外索引。
// 空格子的 id 恒为 0，因此红/蓝方按 id 0 查找不会命中。
// 直接读 cells_ 而不走 at()：这两个函数是评估与选子的热路径，at() 的边界检查
// 与异常构造在里面没有意义（下标本身由循环保证在范围内）。
bool Board::has_piece(Side side, int id) const {
    if (side == Side::None) {
        return false;
    }
    for (const auto& column : cells_) {
        for (const Piece& piece : column) {
            if (piece.side == side && piece.id == id) {
                return true;
            }
        }
    }
    return false;
}

std::optional<Pos> Board::find_piece(Side side, int id) const {
    if (side == Side::None) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < kSize; ++i) {
        for (std::size_t j = 0; j < kSize; ++j) {
            const Piece& piece = cells_[i][j];
            if (piece.side == side && piece.id == id) {
                return Pos{i, j};
            }
        }
    }
    return std::nullopt;
}

// 只统计 side 匹配的格子；由于允许吃己方棋子，结果可能小于 kPiecesPerSide。
// Side::None 不是一个可落子的阵营，按"没有棋子"返回 0，避免悄悄落到蓝方分支。
int Board::count_pieces(Side side) const {
    if (side == Side::None) {
        return 0;
    }
    const std::pair<int, int> counts = count_both_pieces();
    return side == Side::Red ? counts.first : counts.second;
}

// 判胜负时两方都要数，扫一遍比扫两遍省一半格子。
std::pair<int, int> Board::count_both_pieces() const {
    int red = 0;
    int blue = 0;
    for (std::size_t i = 0; i < kSize; ++i) {
        for (std::size_t j = 0; j < kSize; ++j) {
            const Side side = at({i, j}).side;
            red += side == Side::Red ? 1 : 0;
            blue += side == Side::Blue ? 1 : 0;
        }
    }
    return {red, blue};
}

const std::array<Pos, Board::kPiecesPerSide>& Board::start_positions(Side side) {
    switch (side) {
        case Side::Red:
            return kRedStartPositions;
        case Side::Blue:
            return kBlueStartPositions;
        case Side::None:
            break;
    }
    throw std::invalid_argument("初始区只属于红方或蓝方");
}

std::optional<int> Board::start_index(Side side, Pos pos) noexcept {
    if (!is_playable_side(side)) {
        return std::nullopt;
    }

    const auto& positions = start_positions(side);
    for (std::size_t i = 0; i < positions.size(); ++i) {
        if (positions[i] == pos) {
            return static_cast<int>(i);
        }
    }
    return std::nullopt;
}

bool Board::is_valid_layout(const Layout& layout) noexcept {
    std::array<bool, kPiecesPerSide + 1> seen{};
    for (const int id : layout) {
        if (id < 1 || id > kPiecesPerSide || seen[static_cast<std::size_t>(id)]) {
            return false;
        }
        seen[static_cast<std::size_t>(id)] = true;
    }
    return true;
}

void Board::setup_custom(Side side, const Layout& layout) {
    // 只接受红/蓝：None 与任何未来新增的枚举值都无法映射到实际布阵区。
    if (!is_playable_side(side)) {
        throw std::invalid_argument("side 必须是红方或蓝方");
    }

    if (!is_valid_layout(layout)) {
        throw std::invalid_argument("不合法的 layout");
    }

    // 先清空该方棋子再写入，重复调用是“替换”。清空放在校验之后，
    // 非法 layout 不会破坏原棋盘（强异常保证）。
    for (std::size_t x = 0; x < kSize; ++x) {
        for (std::size_t y = 0; y < kSize; ++y) {
            Piece& piece = at({x, y});
            if (piece.side == side) {
                piece = {Side::None, 0};
            }
        }
    }

    // 落位顺序由 start_positions 的坐标表定义，布阵界面与棋盘共用同一份表。
    const auto& start = start_positions(side);
    for (std::size_t i = 0; i < layout.size(); ++i) {
        at(start[i]) = {side, layout[i]};
    }
}

// 输出格式（供 CLI 阅读）：
//     0  1  2  3  4     <- 列号 y
//   0 .  R1 B2 .  .    <- 行号 x 在行首，格子固定 3 个字符宽
// 空格子为 " . "，棋子为 " R<编号>"/" B<编号>"（R=红方，B=蓝方）。
std::string Board::to_string() const {
    std::ostringstream oss;
    oss << ' ';
    for (std::size_t i = 0; i < kSize; ++i) {
        oss << "  " << i;
    }
    oss << '\n';

    for (std::size_t i = 0; i < kSize; ++i) {
        oss << i;
        for (std::size_t j = 0; j < kSize; ++j) {
            const Piece& cell = at({i, j});
            switch (cell.side) {
                case Side::None:
                    oss << " . ";
                    break;
                case Side::Red:
                    oss << " R" << cell.id;
                    break;
                case Side::Blue:
                    oss << " B" << cell.id;
                    break;
            }
        }
        oss << '\n';
    }

    return oss.str();
}

}  // namespace core
