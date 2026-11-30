/// @file src/core/rules_detail.h
/// @brief 规则内部接口：在棋盘上执行已经由规则枚举确认过的着法。
///
/// 这些函数不重复校验完整规则，只给 AI、训练器和 Graph 热路径使用。调用方必须
/// 保证着法来自同一局面的 collect_legal_moves 结果；debug 构建会断言行棋方、选子
/// 与方向，release 构建不承担误用保护。公共入口请使用 rules::apply_move 或
/// core::apply_move_and_settle。

#pragma once

#include "board.h"
#include "rules_view.h"
#include "types.h"

namespace core::rules::detail {

/// @brief 在棋盘上执行一步已确认合法的着法：落点被覆盖，起点清空。
/// @param board 要被修改的棋盘
/// @param view 当前回合视图；`view.board` 必须引用同一个 `board`
/// @param move 来自同一局面 collect_legal_moves 的着法
/// @note 只改棋盘；换手、判胜、清骰由 core::apply_move_and_settle 负责。
void apply_legal_move(Board& board, const RulesView& view, const Move& move);

}  // namespace core::rules::detail
