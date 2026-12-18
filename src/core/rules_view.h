/// @file src/core/rules_view.h
/// @brief 单步规则需要的只读局面视图。

#pragma once

#include <optional>

#include "board.h"
#include "types.h"

namespace core::rules {

/// @brief 单步规则只依赖棋盘、行棋方与当前骰点，不依赖阶段/胜者/布阵标志。
/// @note 棋盘由调用方持有，行棋方和骰点是构造视图时的值。
struct RulesView {
    const Board& board;       ///< 只读棋盘
    Side side;                ///< 当前行棋方
    std::optional<int> dice;  ///< 当前骰点；未掷骰时为空
};

}  // namespace core::rules
