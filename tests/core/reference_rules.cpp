/// @file tests/core/reference_rules.cpp
/// @brief core::rules 的独立参照实现：选子、有序/无序枚举与结算。
///
/// 本文件不 include core/rules.h，也不调用生产规则。修改规则时先改这里或
/// 明确接受 oracle 与新规则一起变化；否则测试会失去对照意义。

#include "reference_rules.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include "core/board.h"

namespace {

/// @brief 按规则文档手写的可选编号：骰点在场只选它，否则取上下最近的两个。
std::vector<int> selectable_ids_manual(const core::GameState& state) {
    std::vector<int> ids;
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const core::Piece piece = state.board.at({x, y});
            if (piece.side == state.current_side) {
                ids.push_back(piece.id);
            }
        }
    }
    std::sort(ids.begin(), ids.end());

    const int dice = state.current_dice.value_or(0);
    if (std::binary_search(ids.begin(), ids.end(), dice)) {
        return {dice};
    }

    int lower = -1;
    int upper = -1;
    for (const int id : ids) {
        if (id < dice) {
            lower = id;  // 升序遍历，最后留下的就是小于骰点的最大值
        } else if (id > dice && upper == -1) {
            upper = id;  // 第一个大于骰点的就是大于侧最近的编号
        }
    }

    std::vector<int> result;
    if (lower != -1) {
        result.push_back(lower);
    }
    if (upper != -1) {
        result.push_back(upper);
    }
    return result;
}

[[nodiscard]] bool in_board(int x, int y) {
    return x >= 0 && y >= 0 && x < static_cast<int>(core::Board::kSize) &&
           y < static_cast<int>(core::Board::kSize);
}

}  // namespace

namespace test_reference {

std::vector<core::Move> legal_moves_ordered(const core::GameState& state) {
    std::vector<core::Move> moves;
    if (!state.current_dice) {
        return moves;
    }
    const std::vector<int> selectable = selectable_ids_manual(state);
    const std::vector<std::pair<int, int>> steps =
        state.current_side == core::Side::Red
            ? std::vector<std::pair<int, int>>{{1, 0}, {0, 1}, {1, 1}}
            : std::vector<std::pair<int, int>>{{-1, 0}, {0, -1}, {-1, -1}};

    for (const int id : selectable) {
        core::Pos from{};
        bool found = false;
        for (std::size_t x = 0; x < core::Board::kSize && !found; ++x) {
            for (std::size_t y = 0; y < core::Board::kSize; ++y) {
                const core::Piece piece = state.board.at({x, y});
                if (piece.side == state.current_side && piece.id == id) {
                    from = {x, y};
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            continue;
        }
        for (const auto& step : steps) {
            const int nx = static_cast<int>(from.x) + step.first;
            const int ny = static_cast<int>(from.y) + step.second;
            if (!in_board(nx, ny)) {
                continue;
            }
            moves.push_back({from, {static_cast<std::size_t>(nx), static_cast<std::size_t>(ny)}});
        }
    }
    return moves;
}

std::vector<core::Move> legal_moves_unordered(const core::GameState& state) {
    std::vector<core::Move> moves;
    if (!state.current_dice) {
        return moves;
    }
    const std::vector<int> selectable = selectable_ids_manual(state);
    const std::vector<std::pair<int, int>> steps =
        state.current_side == core::Side::Red
            ? std::vector<std::pair<int, int>>{{0, 1}, {1, 0}, {1, 1}}
            : std::vector<std::pair<int, int>>{{0, -1}, {-1, 0}, {-1, -1}};

    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const core::Pos from{x, y};
            const core::Piece piece = state.board.at(from);
            if (piece.side != state.current_side) {
                continue;
            }
            if (std::find(selectable.begin(), selectable.end(), piece.id) == selectable.end()) {
                continue;
            }
            for (const auto& step : steps) {
                const int nx = static_cast<int>(x) + step.first;
                const int ny = static_cast<int>(y) + step.second;
                if (!in_board(nx, ny)) {
                    continue;
                }
                moves.push_back(
                    {from, {static_cast<std::size_t>(nx), static_cast<std::size_t>(ny)}});
            }
        }
    }
    return moves;
}

core::GameState settle(const core::GameState& state, const core::Move& move) {
    core::GameState next = state;
    const core::Piece moving = state.board.at(move.from);
    next.board.at(move.from) = {};
    next.board.at(move.to) = moving;
    next.current_dice = std::nullopt;

    const bool red_gone = next.board.count_pieces(core::Side::Red) == 0;
    const bool blue_gone = next.board.count_pieces(core::Side::Blue) == 0;
    core::Side winner = core::Side::None;
    if (red_gone) {
        winner = core::Side::Blue;
    } else if (blue_gone) {
        winner = core::Side::Red;
    } else if (next.board.at({4, 4}).side == core::Side::Red) {
        winner = core::Side::Red;
    } else if (next.board.at({0, 0}).side == core::Side::Blue) {
        winner = core::Side::Blue;
    }

    next.winner = winner;
    if (winner == core::Side::None) {
        next.current_side =
            state.current_side == core::Side::Red ? core::Side::Blue : core::Side::Red;
        next.phase = core::Phase::ThrowingDice;
    } else {
        next.phase = core::Phase::GameOver;
    }
    return next;
}

}  // namespace test_reference
