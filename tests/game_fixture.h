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

/// @brief 逐字段比较两个局面，供结算/读档断言使用。
///
/// 棋盘用 to_string 比较，避免逐格写 25 个 expect。
/// @param a 左值
/// @param b 右值
/// @return 所有字段一致返回 true
[[nodiscard]] inline bool same_state(const core::GameState& a, const core::GameState& b) {
    return a.board.to_string() == b.board.to_string() && a.player1_side == b.player1_side &&
           a.current_side == b.current_side && a.phase == b.phase &&
           a.current_dice == b.current_dice && a.winner == b.winner &&
           a.player1_ready == b.player1_ready && a.player2_ready == b.player2_ready;
}

}  // namespace test_support
