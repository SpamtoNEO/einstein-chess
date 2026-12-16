/// @file src/ai/ai_internal.h
/// @brief AI 模块共用的局面编码与选步辅助函数。
///
/// 决策的可复现性由“种子 + 局面”保证：每次决策都重新构造引擎，不保存搜索状态。

#pragma once

#include <cstdint>
#include <optional>
#include <random>
#include <vector>

#include "core/board.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"

namespace ai::detail {

/// @brief 搜索中判定两个分值是否同分的容差。
inline constexpr double kMoveTieEpsilon = 1.0e-9;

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

/// @brief 在完全同分的着法中按“更接近目标 → 斜向 → 固定种子随机”选一个。
/// @param state 当前对局状态，用于构造随机引擎
/// @param moves 已判定为最优的着法，必须非空
/// @param root 进行选择的一方
/// @return 从 moves 中选出的着法
[[nodiscard]] core::Move pick_tied_move(const core::GameState& state,
                                        const std::vector<core::Move>& moves, core::Side root);

}  // namespace ai::detail
