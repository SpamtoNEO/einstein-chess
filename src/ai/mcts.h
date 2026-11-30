/// @file src/ai/mcts.h
/// @brief 带机会节点的蒙特卡洛树搜索接口。
///
/// 树在走子节点与机会节点之间交替：走子节点按 PUCT 选择，机会节点按 1..kDiceFaceCount 等概率
/// 采样骰点；叶节点用固定深度 Expectiminimax 估值。

#pragma once

#include "ai.h"
#include "core/game_state.h"
#include "core/types.h"

namespace ai::detail {

class NtupleWeights;

/// @brief 用蒙特卡洛树搜索为当前回合方选择一步走法。
/// @param state 当前对局状态
/// @param config 模拟次数、叶节点搜索深度与探索系数
/// @param ntuple 可选的 n-tuple 叶节点评估；为空时用竞速表
/// @return 一步合法走法
/// @throws std::invalid_argument 枚举不到任何合法着法
[[nodiscard]] core::Move choose_mcts(const core::GameState& state, const MctsConfig& config,
                                     const NtupleWeights* ntuple = nullptr);

}  // namespace ai::detail
