/// @file tests/core/reference_rules.h
/// @brief 规则测试的参照实现。只共用局面数据结构，避免与生产代码共享待验证的判断。

#pragma once

#include <vector>

#include "core/game_state.h"
#include "core/types.h"

namespace test_reference {

/// @brief 按选子和方向顺序列出合法走法，验证搜索依赖的枚举顺序。
[[nodiscard]] std::vector<core::Move> legal_moves_ordered(const core::GameState& state);

/// @brief 按棋盘扫描顺序列出合法走法，排序后用于比较集合。
[[nodiscard]] std::vector<core::Move> legal_moves_unordered(const core::GameState& state);

/// @brief 在副本上完成走子、判胜、换手与清骰，返回结算后的局面。
/// @pre move 是当前局面的合法走法。
[[nodiscard]] core::GameState settle(const core::GameState& state, const core::Move& move);

}  // namespace test_reference
