/// @file src/ai/ai_internal.h
/// @brief AI 模块共用的局面编码与选步辅助函数。
///
/// 种子和局面决定抽签引擎的初始状态。实际选步还取决于搜索配置、缓存和限时内完成的工作。

#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>
#include <random>
#include <vector>

#include "ai.h"
#include "core/board.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"

namespace ai::detail {

/// @brief 标志只传递停止请求，不同步其他数据。空指针表示不检查取消。
/// @throws SearchCancelled 收到停止请求，终止整次决策。
inline void check_cancelled(const std::atomic_bool* cancelled) {
    if (cancelled && cancelled->load(std::memory_order_relaxed)) {
        throw SearchCancelled{};
    }
}

/// @brief 与最高分相差不超过此值就算并列。只影响选步，不修改搜索回传的分数。
inline constexpr double kMoveTieEpsilon = 1.0e-12;

/// @brief 先求最高分，再逐一比较，避免依次比较相邻分数时扩大并列范围。
[[nodiscard]] inline bool tied_score(double score, double best) noexcept {
    return score == best || std::abs(score - best) <= kMoveTieEpsilon;
}

/// @brief 搜索用的棋格编码。空格为 0，红方保留原编号，蓝方加上每方棋子数。
[[nodiscard]] inline std::uint8_t cell_code(const core::Piece& piece) noexcept {
    if (piece.side == core::Side::Red) {
        return static_cast<std::uint8_t>(piece.id);
    }
    if (piece.side == core::Side::Blue) {
        return static_cast<std::uint8_t>(piece.id + core::Board::kPiecesPerSide);
    }
    return 0;
}

/// @brief 按当前种子与局面构造抽签引擎。
/// @param state 当前对局状态
/// @return 只由种子和局面决定的引擎
[[nodiscard]] std::mt19937 make_engine(const core::GameState& state);

/// @brief 建树或建图前取唯一走法或第一手立即胜着，仍需搜索时返回空。
/// @throws std::invalid_argument 没有合法走法
[[nodiscard]] std::optional<core::Move> direct_move(const core::GameState& state,
                                                    const core::rules::LegalMoveList& moves);

struct ScoredMove {
    core::Move move;
    double score;
};

/// @brief 期望搜索和图搜索从已算完的根着法中选最高分，并列时依次看距离、斜向和固定种子抽签。
/// @throws std::invalid_argument 候选为空或评分包含非有限数
[[nodiscard]] core::Move pick_best_move(const core::GameState& state,
                                        const std::vector<ScoredMove>& moves);

}  // namespace ai::detail
