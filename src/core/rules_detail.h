/// @file src/core/rules_detail.h
/// @brief 在原棋盘上执行已由规则层枚举的合法走法。

#pragma once

#include "board.h"
#include "rules_view.h"
#include "types.h"

namespace core::rules::detail {

/// @brief 修改棋盘并返回胜方或 Side::None。换手和清骰由对局层负责。
/// @pre view 引用同一块非终局棋盘 board，move 来自该视图的 collect_legal_moves。
/// @note 选子和方向只用断言检查。未经枚举的外部输入应交给 rules::apply_move。
/// @throws std::invalid_argument 缺少骰点。
/// @throws std::out_of_range 坐标越界，调试构建可能先触发断言。
[[nodiscard]] Side apply_legal_move_and_check_winner(Board& board, const RulesView& view,
                                                     const Move& move);

}  // namespace core::rules::detail
