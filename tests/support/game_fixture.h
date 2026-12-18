/// @file tests/support/game_fixture.h
/// @brief 供测试构造局面和比较状态，不调用规则实现。

#pragma once

#include <cstddef>
#include <optional>

#include "core/board.h"
#include "core/game_state.h"
#include "core/types.h"

namespace test_support {

/// @brief 创建双方均已就绪的思考阶段局面，玩家一执红。
/// @note 棋盘初始为空，调用方负责摆棋。
[[nodiscard]] inline core::GameState make_thinking_state(core::Side current, int dice) {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = current;
    state.phase = core::Phase::Thinking;
    state.current_dice = dice;
    state.player1_ready = true;
    state.player2_ready = true;
    return state;
}

/// @brief 直接覆盖目标格，不检查棋规。
/// @throws std::out_of_range 坐标越界。
inline void put_piece(core::GameState& state, core::Pos pos, core::Side side, int id) {
    state.board.at(pos) = {side, id};
}

/// @brief 比较局面的全部字段和每个棋格。
[[nodiscard]] inline bool same_state(const core::GameState& lhs, const core::GameState& rhs) {
    if (lhs.player1_side != rhs.player1_side || lhs.current_side != rhs.current_side ||
        lhs.phase != rhs.phase || lhs.current_dice != rhs.current_dice ||
        lhs.winner != rhs.winner || lhs.player1_ready != rhs.player1_ready ||
        lhs.player2_ready != rhs.player2_ready) {
        return false;
    }

    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const auto& a = lhs.board.at({x, y});
            const auto& b = rhs.board.at({x, y});
            if (a.side != b.side || a.id != b.id) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace test_support
