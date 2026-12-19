/// @file tools/ntuple_training.h
/// @brief n-tuple 离线训练的单样本更新与编号对称性。

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

#include "ai/ntuple.h"
#include "core/board.h"
#include "core/dice.h"
#include "core/game_state.h"
#include "core/types.h"

namespace ntuple_training {

struct Sample {
    core::GameState state;
    double target = 0.5;
};

// 同时反转一方的编号和骰点，选子规则中的上下两个候选互换，可走的格子不变。
inline core::GameState reverse_numbers(core::GameState state, core::Side side) {
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            auto& piece = state.board.at({x, y});
            if (piece.side == side) {
                piece.id = core::Board::kPiecesPerSide + 1 - piece.id;
            }
        }
    }
    if (state.current_side == side && state.current_dice) {
        state.current_dice = core::kDiceFaceCount + 1 - *state.current_dice;
    }
    return state;
}

/// @brief 权重和更新量都按 float 存放，缩窄前先检查范围。
/// @throws std::overflow_error 数值非有限或超出 float 范围。
inline float checked_weight(double value) {
    if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max()) {
        throw std::overflow_error("权重更新超出 float 范围，请检查学习率和 L2 正则系数");
    }
    return static_cast<float>(value);
}

/// @brief 按行棋方的最终得分更新一次，并保持编号反转对称性。
/// @pre 模型从全零权重开始训练，样本取自尚未分胜负的局面。
/// @throws std::overflow_error 更新量或更新后的权重超出范围时中止训练。
inline void train_sample(ai::detail::NtupleWeights& model, const Sample& sample,
                         double learning_rate, double l2) {
    const auto& state = sample.state;
    const double gradient = model.value(state, state.current_side) - sample.target;
    const auto red = reverse_numbers(state, core::Side::Red);
    const auto blue = reverse_numbers(state, core::Side::Blue);
    const auto both = reverse_numbers(red, core::Side::Blue);
    const std::array indices{model.active_indices(state), model.active_indices(red),
                             model.active_indices(blue), model.active_indices(both)};

    // 四种编号共享一次更新。有些表只看到一方，重复命中同一项时也只写入同一个新值。
    auto& weights = model.weights();
    for (std::size_t i = 0; i < indices.front().size(); ++i) {
        const std::size_t base = i * ai::detail::kNtupleTableSize;
        const float old = weights[base + indices.front()[i]];
        // 保留先舍入更新量、再做减法的顺序。用 double 检查差值后才写入权重。
        const float change = checked_weight(learning_rate * (gradient + l2 * old));
        const float updated = checked_weight(static_cast<double>(old) - change);
        for (const auto& variant : indices) {
            weights[base + variant[i]] = updated;
        }
    }
}

}  // namespace ntuple_training
