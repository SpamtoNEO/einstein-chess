/// @file src/ai/baseline.h
/// @brief 一层基线：随机、贪婪与防守。
///
/// 三者都不做深层搜索，只用来给对手池提供“风格不同但可复现”的陪练，
/// 也用作棋力实验的对照组。它们通过 `SearchKind` 由 `decide_move()` 分发，
/// 不参与界面档位。

#pragma once

#include "core/game_state.h"
#include "core/types.h"

namespace ai::detail {

/// @brief 随机：在全部合法着法中均匀挑一步，不考虑吃子、位置或胜负。
/// @param state 轮到当前行棋方走子、骰点已定的局面
/// @return 选中的着法；无合法着法时抛出 `std::invalid_argument`
[[nodiscard]] core::Move choose_random_move(const core::GameState& state);

/// @brief 贪婪：枚举合法着法，走完后用竞速表给结果打分，取最高分。
/// @param state 轮到当前行棋方走子、骰点已定的局面
/// @return 选中的着法；无合法着法时抛出 `std::invalid_argument`
[[nodiscard]] core::Move choose_greedy_move(const core::GameState& state);

/// @brief 防守：先判立即胜，再最小化对手六个骰面里“能立刻赢”与“能吃我方领跑子”的面数，
///        最后比领跑子到目标角的距离。
/// @param state 轮到当前行棋方走子、骰点已定的局面
/// @return 选中的着法；无合法着法时抛出 `std::invalid_argument`
[[nodiscard]] core::Move choose_defense_move(const core::GameState& state);

}  // namespace ai::detail
