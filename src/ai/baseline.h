/// @file src/ai/baseline.h
/// @brief 一层启发式基线：贪婪与防守。
///
/// 两者都不做深层搜索，只用来给对手池提供“风格不同但可复现”的陪练。
/// 它们通过 `SearchKind::Greedy` / `SearchKind::Defense` 由 `decide_move()` 分发，
/// 不参与界面档位。

#pragma once

#include "core/game_state.h"
#include "core/types.h"

namespace ai::detail {

/// @brief 贪婪：枚举合法着法，走完后用竞速表给结果打分，取最高分。
/// @param state 轮到当前行棋方走子、骰点已定的局面
/// @return 选中的着法；无合法着法时返回默认构造的 `Move`
[[nodiscard]] core::Move choose_greedy_move(const core::GameState& state);

/// @brief 防守：先判立即胜，再最小化对手六个骰面里“能立刻赢”与“能吃我方领跑子”的面数，
///        最后比领跑子到目标角的距离。
/// @param state 轮到当前行棋方走子、骰点已定的局面
/// @return 选中的着法；无合法着法时返回默认构造的 `Move`
[[nodiscard]] core::Move choose_defense_move(const core::GameState& state);

}  // namespace ai::detail
