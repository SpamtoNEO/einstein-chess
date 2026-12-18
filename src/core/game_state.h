/// @file src/core/game_state.h
/// @brief 对局阶段与局面快照。

#pragma once

#include <cstdint>
#include <optional>

#include "board.h"
#include "dice.h"
#include "rules_view.h"
#include "types.h"

namespace core {

/// @brief 布阵完成后交替掷骰和走子，任一方获胜后进入终局。
/// @note Thinking 只表示骰点已确定。谁走由 current_side 决定。
enum class Phase : std::uint8_t { LayOut = 0, ThrowingDice = 1, Thinking = 2, GameOver = 4 };

/// @brief 存档和随机种子使用的阶段编码中，3 专指另一方已掷骰。
inline constexpr int kOtherThinkingCode = 3;

/// @brief 单个时刻的局面。走子记录和随机流由 Game 持有，搜索只复制局面。
/// @note 纯数据；单步规则在 core::rules，阶段流转在 core::Game，这里不复制规则。
struct GameState {
    Board board;                        ///< 5x5 棋盘
    Side player1_side{Side::None};      ///< 发起方（CLI/GUI 中即人类）的阵营
    Side current_side{Side::None};      ///< 当前轮到哪一方；布阵阶段为 None
    Phase phase{Phase::LayOut};         ///< 当前阶段
    std::optional<int> current_dice{};  ///< 骰子点数 1..kDiceFaceCount；未掷或结算后为空
    Side winner{Side::None};            ///< 胜者；未分胜负为 None，仅 GameOver 阶段有意义
    bool player1_ready{false};          ///< player1_side 一方是否已提交布阵
    bool player2_ready{false};          ///< 另一方是否已提交布阵

    /// @brief 存档和 AI 随机种子共用的稳定编码。思考方从两个阵营字段推导。
    [[nodiscard]] int phase_code() const noexcept {
        if (phase == Phase::Thinking && current_side != player1_side) {
            return kOtherThinkingCode;
        }
        return static_cast<int>(phase);
    }

    /// @brief 借用当前棋盘，复制行棋方与骰点。局面改变后应重新取得视图。
    /// @note 视图不能比原棋盘活得更久，勿保留从临时局面取得的视图。
    [[nodiscard]] rules::RulesView rules_view() const noexcept {
        return {board, current_side, current_dice};
    }
};

}  // namespace core
