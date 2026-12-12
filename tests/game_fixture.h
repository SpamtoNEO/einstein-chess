/// @file tests/game_fixture.h
/// @brief 回归测试共用的局面构造与状态比较辅助。
///
/// 只依赖 core 的数据定义，不调用规则实现。用例自己决定棋盘内容；
/// 这里只消除“每个测试都手写一遍 phase/player1_side/current_side”的重复。

#pragma once

#include <optional>

#include "core/board.h"
#include "core/game_state.h"
#include "core/types.h"

namespace test_support {

/// @brief 构造一个正在思考的测试局面：红方为 player1，骰点已知。
///
/// 双方布阵标志都置为已就绪；需要布阵阶段的用例应显式改回 LayOut 并调整标志。
/// phase 与 current_side 保持一致，避免测试夹具自己制造非法阶段。
/// @param current 当前行棋方
/// @param dice 当前骰点
/// @return 已设置 player1_side/current_side/phase/current_dice 的局面
[[nodiscard]] inline core::GameState make_thinking_state(core::Side current, int dice) {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = current;
    state.phase =
        (current == core::Side::Red) ? core::Phase::Player1Thinking : core::Phase::Player2Thinking;
    state.current_dice = dice;
    state.player1_ready = true;
    state.player2_ready = true;
    return state;
}

/// @brief 在局面上放置一枚棋子。
/// @param state 目标局面
/// @param pos 棋盘坐标
/// @param side 棋子颜色
/// @param id 棋子编号
inline void put_piece(core::GameState& state, core::Pos pos, core::Side side, int id) {
    state.board.at(pos) = {side, id};
}

/// @brief 逐字段比较两个局面，包括 5x5 棋盘的每一格。
/// @note current_dice 是 optional，直接比较即可同时覆盖“有骰子/无骰子”。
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
