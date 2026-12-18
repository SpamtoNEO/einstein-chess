/// @file src/ai/graph.h
/// @brief 有界可达状态图上的反向归纳接口。

#pragma once

#include <atomic>

#include "config.h"
#include "core/game_state.h"
#include "core/types.h"
#include "endgame.h"

namespace ai::detail {

class NtupleWeights;

/// @brief 用有界可达状态图搜索为当前回合方选择一步走法。
/// @pre state 是已校验的思考阶段局面。
/// @param config 图节点预算
/// @param ntuple 可选的边界评估；为空时用竞速表
/// @param probe 当前盘面的剩余棋子计数，留空时不查四子表
/// @param cancelled 建图和反向求值共用的取消标志
/// @throws std::runtime_error 启用四子表后，搜索中需要查表但加载失败。
/// @throws std::invalid_argument 枚举不到任何合法着法
/// @throws SearchCancelled 检测到取消请求
[[nodiscard]] core::Move choose_graph(const core::GameState& state, const GraphConfig& config,
                                      const NtupleWeights* ntuple = nullptr,
                                      endgame::Probe probe = {},
                                      const std::atomic_bool* cancelled = nullptr);

}  // namespace ai::detail
