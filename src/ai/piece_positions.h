/// @file src/ai/piece_positions.h
/// @brief 期望搜索按阵营和编号定位棋子，并用同一份索引表示置换表中的棋盘。

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/board.h"

namespace ai::detail {

/// @brief 在合法棋盘上，每个编号至多出现一次。先排红方再排蓝方，0 表示已被吃。
class PiecePositions {
public:
    using Squares = std::array<std::uint8_t, 2 * core::Board::kPiecesPerSide>;

    explicit PiecePositions(const core::Board& board) {
        for (std::size_t x = 0; x < core::Board::kSize; ++x) {
            for (std::size_t y = 0; y < core::Board::kSize; ++y) {
                const auto& piece = board.at({x, y});
                if (piece.side != core::Side::None) {
                    squares_[index(piece)] = encode({x, y});
                }
            }
        }
    }

    /// @brief 在落子前的棋盘上推算新位置。吃己方时也要删去目标格的编号。
    [[nodiscard]] PiecePositions after(const core::Board& board, const core::Move& move) const {
        auto next = *this;
        const auto& captured = board.at(move.to);
        if (captured.side != core::Side::None) {
            next.squares_[index(captured)] = 0;
        }
        next.squares_[index(board.at(move.from))] = encode(move.to);
        return next;
    }

    /// @brief 按合法阵营与编号查找棋子。
    [[nodiscard]] std::optional<core::Pos> find(core::Side side, int id) const {
        const auto square = squares_[index({side, id})];
        if (square == 0) {
            return std::nullopt;
        }
        const std::size_t offset = square - 1;
        return core::Pos{offset / core::Board::kSize, offset % core::Board::kSize};
    }

    [[nodiscard]] const Squares& squares() const noexcept {
        return squares_;
    }

private:
    static std::size_t index(core::Piece piece) {
        const int offset = piece.side == core::Side::Red ? 0 : core::Board::kPiecesPerSide;
        return static_cast<std::size_t>(offset + piece.id - 1);
    }

    static std::uint8_t encode(core::Pos pos) {
        return static_cast<std::uint8_t>(pos.x * core::Board::kSize + pos.y + 1);
    }

    Squares squares_{};
};

}  // namespace ai::detail
