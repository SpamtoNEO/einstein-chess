/// @file src/core/rules_detail.h
/// @brief 规则内部接口：执行已经由规则枚举确认过的着法。
///
/// 这些函数不重复校验完整规则，只给 AI、训练器和 Graph 热路径使用。调用方必须
/// 保证着法来自同一局面的 collect_legal_moves 结果；debug 构建会断言关键前置条件，
/// release 构建不承担误用保护。公共入口请使用 rules::apply_move 或
/// core::apply_move_and_settle。

#pragma once

#include "rules.h"

namespace core::rules::detail {

/// @brief 执行一步已确认合法的着法：落点被覆盖，起点清空。
/// @param state 当前状态；必须处于思考阶段且 current_dice 有值
/// @param move 来自同一局面 collect_legal_moves 的着法
/// @note 只改棋盘；换手、判胜、清骰由 apply_legal_move_and_settle 负责。
void apply_legal_move(GameState& state, const Move& move);

/// @brief 在 state 的副本上执行已确认合法的着法并完成结算。
/// @return 新状态；结算顺序与 core::apply_move_and_settle 完全一致
[[nodiscard]] GameState apply_legal_move_and_settle(const GameState& state, const Move& move);

}  // namespace core::rules::detail
