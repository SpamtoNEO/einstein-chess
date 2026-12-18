/// @file src/core/validation.h
/// @brief 局面状态的一致性校验。

#pragma once

#include <string>
#include <vector>

#include "game_state.h"

namespace core {

/// @brief 一条局面状态问题，供存档错误提示与测试断言使用。
struct StateIssue {
    std::string field;    ///< 出问题的字段名，例如 current_side
    std::string message;  ///< 面向用户的中文原因
};

/// @brief 校验局面字段、棋盘和阶段之间的一致性，不推断到达该局面的走子历史。
/// @return 全部问题及对应字段。空列表表示这份局面通过校验。
[[nodiscard]] std::vector<StateIssue> validate_state(const GameState& state);

/// @brief 需要拒绝非法局面时使用。
/// @throws std::invalid_argument what() 逐条列出字段名与中文原因，可直接展示
void require_valid_state(const GameState& state);

}  // namespace core
