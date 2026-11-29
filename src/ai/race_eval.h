/// @file src/ai/race_eval.h
/// @brief 手写竞速评估：单方到达目标角的分布与双方胜率。

#pragma once

#include "core/game_state.h"
#include "core/types.h"

namespace ai::detail {

/// @brief 到对方目标角的最少步数，按 Chebyshev 距离计算。
/// @param pos 棋子位置
/// @param side 棋子所属方
/// @return 红方到右下角、蓝方到左上角的最少步数
[[nodiscard]] int distance_to_goal(core::Pos pos, core::Side side);

/// @brief 双方都按竞速表独立推进时的胜率。
/// @param state 当前对局状态
/// @param root 评估视角的一方
/// @return root 的胜率，范围 [0, 1]
[[nodiscard]] double win_rate(const core::GameState& state, core::Side root);

/// @brief 当前局面对 root 的胜率评估。
/// @param state 当前对局状态
/// @param root 评估视角的一方
/// @return root 的胜率，范围 [0, 1]
[[nodiscard]] double evaluate(const core::GameState& state, core::Side root);

}  // namespace ai::detail
