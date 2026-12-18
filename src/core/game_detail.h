/// @file src/core/game_detail.h
/// @brief 在局面副本上结算已由规则层枚举的合法走法。

#pragma once

#include "game_state.h"
#include "types.h"

namespace core::detail {

/// @pre state 处于合法的 Thinking 阶段，move 来自该局面的 collect_legal_moves。
/// @return 与 apply_move_and_settle 相同的新状态，省去重复的走法校验。
/// @note 未经枚举的外部输入应交给 apply_move_and_settle。
/// @throws std::invalid_argument 缺少骰点。
/// @throws std::out_of_range 坐标越界。
[[nodiscard]] GameState apply_legal_move_and_settle(const GameState& state, const Move& move);

}  // namespace core::detail
