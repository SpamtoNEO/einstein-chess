/// @file src/core/game_detail.h
/// @brief 对局内部接口：在状态副本上执行已确认合法的着法并完成结算。
///
/// 仅供 AI、训练器和 Graph 热路径使用。调用方必须保证着法来自同一局面的
/// collect_legal_moves 结果；debug 构建会校验着法，release 构建不承担误用保护。
/// 公共入口请使用 core::apply_move_and_settle。

#pragma once

#include "game_state.h"
#include "types.h"

namespace core::detail {

/// @brief 在合法非终局 state 的副本上执行已确认合法的着法并完成结算。
/// @return 新状态；结算顺序与 core::apply_move_and_settle 完全一致
[[nodiscard]] GameState apply_legal_move_and_settle(const GameState& state, const Move& move);

}  // namespace core::detail
