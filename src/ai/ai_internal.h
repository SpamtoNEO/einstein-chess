/// @file src/ai/ai_internal.h
/// @brief AI 模块内部共享的随机引擎构造接口。
///
/// 决策的可复现性由“种子 + 局面”保证：每次决策都重新构造引擎，不保存搜索状态。

#pragma once

#include <random>

#include "core/game_state.h"

namespace ai::detail {

/// @brief 按当前种子与局面构造抽签引擎。
/// @param state 当前对局状态
/// @return 只由种子和局面决定的引擎
[[nodiscard]] std::mt19937 make_engine(const core::GameState& state);

}  // namespace ai::detail
