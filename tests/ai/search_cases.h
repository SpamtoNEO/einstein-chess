/// @file tests/ai/search_cases.h
/// @brief ai_search 按主题拆分的测试入口和共用配置。

#pragma once

#include "ai/ai.h"

namespace search_cases {

// 搜索本身的回归用例保留无表配置，避免小残局直接查表，绕过待测算法。
inline ai::PlayerConfig without_table(ai::Level level) {
    auto config = *ai::level_preset(level);
    config.use_endgame_table = false;
    return config;
}

void check_race_evaluation();
void check_ntuple_weights();
void check_expectiminimax();

}  // namespace search_cases
