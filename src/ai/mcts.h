/// @file src/ai/mcts.h
/// @brief 带机会节点的蒙特卡洛树搜索接口。
///
/// 模拟中双方优先取立即胜着。否则先按静态评分试遍候选，再由 UCT 分配模拟次数。
/// 掷骰时先抽骰面，在同一局面下让合法着法列表相同的骰面共用一个走子节点。

#pragma once

#include <atomic>

#include "ai.h"
#include "core/game_state.h"
#include "core/types.h"
#include "endgame.h"

namespace ai::detail {

class NtupleWeights;

/// @brief 模拟截断时从根方视角估计胜率。深度为零时直接估分，也用于排列待试走法。
/// @return 用于累计的收益，范围为 [0, 1]。
/// @throws SearchCancelled 补搜期间检测到取消请求。
/// @throws std::runtime_error 补搜需要查表但加载失败。
[[nodiscard]] double mcts_leaf_value(const core::GameState& state, int depth, core::Side root,
                                     const NtupleWeights* ntuple = nullptr,
                                     endgame::Probe probe = {},
                                     const std::atomic_bool* cancelled = nullptr);

/// @brief 用蒙特卡洛树搜索为当前回合方选择一步走法。
/// @pre state 是已校验的思考阶段局面。
/// @param config 模拟次数、截断时的补搜深度与探索系数
/// @param ntuple 用于走法排序和截断估值的可选权重，留空时用竞速表
/// @param probe 当前盘面的剩余棋子计数，留空时不查四子表
/// @param cancelled 模拟和叶节点补搜共用的取消标志
/// @throws std::runtime_error 启用四子表后，搜索中需要查表但加载失败。
/// @throws std::invalid_argument 枚举不到任何合法着法
/// @throws SearchCancelled 检测到取消请求
[[nodiscard]] core::Move choose_mcts(const core::GameState& state, const MctsConfig& config,
                                     const NtupleWeights* ntuple = nullptr,
                                     endgame::Probe probe = {},
                                     const std::atomic_bool* cancelled = nullptr);

}  // namespace ai::detail
