/// @file src/ai/race_eval.h
/// @brief 手写竞速评估：单方到达目标角的分布与双方胜率。

#pragma once

#include "core/board.h"
#include "core/game_state.h"
#include "core/types.h"

namespace ai::detail {

/// @brief 到对方目标角的最少步数，按 Chebyshev 距离计算。
/// @param pos 棋子位置
/// @param side 棋子所属方
/// @return 红方到右下角、蓝方到左上角的最少步数
[[nodiscard]] int distance_to_goal(core::Pos pos, core::Side side);

/// @brief 双方的竞速表下标。搜索从根局面计算一次，之后只更新走子涉及的编号。
class RaceCodes {
public:
    explicit RaceCodes(const core::Board& board);

    /// @brief 在落子前的棋盘上，根据合法着法推算新下标。
    [[nodiscard]] RaceCodes after(const core::Board& board, const core::Move& move) const;

    /// @brief 用当前下标评估胜率，state 必须与下标对应。
    [[nodiscard]] double win_rate(const core::GameState& state, core::Side root) const;

    [[nodiscard]] bool operator==(const RaceCodes& other) const noexcept {
        return red_ == other.red_ && blue_ == other.blue_;
    }

private:
    int red_ = 0;
    int blue_ = 0;
};

/// @brief 双方都按竞速表独立推进时的胜率。
/// @param state 当前对局状态
/// @param root 评估视角的一方
/// @return root 的胜率，范围 [0, 1]
[[nodiscard]] double win_rate(const core::GameState& state, core::Side root);

/// @brief 当前局面对 root 的胜率评估。
/// @param state 当前对局状态
/// @param root 评估视角的一方
/// @return root 的胜率，范围 [0, 1]
[[nodiscard]] double evaluate(const core::GameState& state, core::Side root);

}  // namespace ai::detail
