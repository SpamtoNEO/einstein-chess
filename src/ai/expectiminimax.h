/// @file src/ai/expectiminimax.h
/// @brief 固定深度的 Expectiminimax 搜索接口。

#pragma once

#include "core/game_state.h"
#include "core/types.h"

namespace ai::detail {

class NtupleWeights;
class TranspositionTable;

/// @brief 走子节点的 Expectiminimax 值。
/// @param state 当前对局状态
/// @param depth 剩余搜索层数，按 ply 计
/// @param root 评估视角的一方
/// @param ntuple 可选的 n-tuple 叶节点评估；为空时用竞速表
/// @param tt 机会节点置换表；Expectiminimax 生产路径总是传入，MCTS 叶节点修正传空表示
///           本次叶搜索不另建表（不是用户可选项）
/// @return root 视角的局面值
[[nodiscard]] double search_move_node(const core::GameState& state, int depth, core::Side root,
                                      const NtupleWeights* ntuple = nullptr,
                                      TranspositionTable* tt = nullptr);

/// @brief 掷骰节点的期望值，对 1..kDiceFaceCount 点等概率求平均。
/// @param state 当前对局状态
/// @param depth 剩余搜索层数，按 ply 计
/// @param root 评估视角的一方
/// @param ntuple 可选的 n-tuple 叶节点评估；为空时用竞速表
/// @param tt 机会节点置换表；Expectiminimax 生产路径总是传入，MCTS 叶节点修正传空表示
///           本次叶搜索不另建表（不是用户可选项）
/// @return root 视角的局面值
[[nodiscard]] double search_chance_node(const core::GameState& state, int depth, core::Side root,
                                        const NtupleWeights* ntuple = nullptr,
                                        TranspositionTable* tt = nullptr);

/// @brief 用 Expectiminimax 为当前回合方选择一步走法。
/// @param state 当前对局状态
/// @param max_depth 搜索深度，按 ply 计；小于 1 时按 1 处理
/// @param ntuple 可选的 n-tuple 叶节点评估；为空时用竞速表
/// @return 一步合法走法
/// @throws std::invalid_argument 枚举不到任何合法着法
[[nodiscard]] core::Move choose_expectiminimax(const core::GameState& state, int max_depth,
                                               const NtupleWeights* ntuple = nullptr);

}  // namespace ai::detail
