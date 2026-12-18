/// @file tests/core/reference_rules.h
/// @brief 独立于 core::rules 的规则参照实现，用作 enumerate/settle 的对照 oracle。
///
/// 这里的选子、方向、边界与结算全部按规则文档手写，不调用 core::rules。
/// 共享同一套实现会让“生产代码与测试一致”退化成自证，因此本文件只依赖
/// Board/GameState/Piece 这些数据定义，不依赖规则实现。

#pragma once

#include <vector>

#include "core/game_state.h"
#include "core/types.h"

namespace test_reference {

/// @brief 按“选子顺序 → 棋子位置 → 红/蓝方向表”生成有序着法。
///
/// 顺序与 core::rules::collect_legal_moves 的契约一致，用于验证 AI 依赖的
/// 固定枚举顺序，而不是只验证集合相等。
/// @param state 含行棋方与骰点的局面
/// @return 按契约顺序排列的合法着法
[[nodiscard]] std::vector<core::Move> legal_moves_ordered(const core::GameState& state);

/// @brief 按棋盘扫描顺序生成合法着法，用于集合对照。
///
/// 不保证顺序；调用方通常排序后再与生产结果比较。
/// @param state 含行棋方与骰点的局面
/// @return 合法着法集合
[[nodiscard]] std::vector<core::Move> legal_moves_unordered(const core::GameState& state);

/// @brief 按规则文档手写“走一步并结算”的期望结果。
///
/// 覆盖落子覆盖、对方全灭、抵达目标角、换手清骰四条规则；
/// 不调用 core::rules 的判胜或结算函数。
/// @param state 走子前局面
/// @param move 待执行的着法
/// @return 结算后的局面
[[nodiscard]] core::GameState settle(const core::GameState& state, const core::Move& move);

}  // namespace test_reference
