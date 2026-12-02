/// @file src/ai/expectiminimax.cpp
/// @brief 固定深度的 Expectiminimax 搜索实现。
///
/// 己方/对方是 MAX/MIN 节点，掷骰是 CHANCE 节点（1..kDiceFaceCount 等概率），叶节点用竞速
/// 胜率评估。搜索只读传入局面，CHANCE 节点只改自己的副本。

#include "expectiminimax.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <random>
#include <stdexcept>
#include <vector>

#include "ai_internal.h"
#include "core/board.h"
#include "core/dice.h"
#include "core/game.h"
#include "core/game_detail.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "ntuple.h"
#include "race_eval.h"
#include "transposition.h"

namespace ai::detail {

namespace {

// 终局值略高于/低于任何 [0,1] 的胜率，并让"更早获胜/更晚失败"更优。
constexpr double kTerminalEpsilon = 1.0e-6;

double leaf_value(const core::GameState& state, core::Side root, const NtupleWeights* ntuple) {
    if (ntuple != nullptr) {
        return ntuple->value(state, root);
    }
    return evaluate(state, root);
}

double terminal_value(core::Side winner, core::Side root, int depth) {
    if (winner == core::Side::None) {
        return 0.0;
    }
    // 加/减 depth 让"更早获胜"优于"更晚获胜"，"更晚失败"优于"更早失败"。
    if (winner == root) {
        return 1.0 + kTerminalEpsilon * static_cast<double>(depth);
    }
    return -kTerminalEpsilon * static_cast<double>(depth);
}

}  // namespace

double search_move_node(const core::GameState& state, int depth, core::Side root,
                        const NtupleWeights* ntuple, TranspositionTable* tt) {
    if (depth <= 0) {
        return leaf_value(state, root, ntuple);
    }
    if (state.winner != core::Side::None) {
        return terminal_value(state.winner, root, depth);
    }

    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(state.rules_view());
    if (moves.empty()) {
        // 正常对局不会出现；搜索到异常局面时退化为静态评估，而不是抛异常中断整次搜索。
        return leaf_value(state, root, ntuple);
    }

    const bool maximizing = (state.current_side == root);
    double best = maximizing ? -std::numeric_limits<double>::infinity()
                             : std::numeric_limits<double>::infinity();
    for (const core::Move& move : moves) {
        const core::GameState child = core::detail::apply_legal_move_and_settle(state, move);
        double value = 0.0;
        if (child.winner != core::Side::None) {
            value = terminal_value(child.winner, root, depth);
        } else {
            value = search_chance_node(child, depth - 1, root, ntuple, tt);
        }
        if (maximizing) {
            best = std::max(best, value);
        } else {
            best = std::min(best, value);
        }
    }
    return best;
}

double search_chance_node(const core::GameState& state, int depth, core::Side root,
                          const NtupleWeights* ntuple, TranspositionTable* tt) {
    if (depth <= 0) {
        return leaf_value(state, root, ntuple);
    }
    if (state.winner != core::Side::None) {
        return terminal_value(state.winner, root, depth);
    }

    double cached = 0.0;
    if (tt != nullptr && tt->lookup(state, depth, cached)) {
        return cached;
    }

    // 骰子对双方公开，但当前方要先知道点数才能选子，因此 CHANCE 在走子节点之前。
    // 复用同一个副本逐点设置；search_move_node 只读，不会修改它。
    core::GameState with_dice = state;
    double sum = 0.0;
    for (int dice = 1; dice <= core::kDiceFaceCount; ++dice) {
        with_dice.current_dice = dice;
        sum += search_move_node(with_dice, depth, root, ntuple, tt);
    }
    const double value = sum / static_cast<double>(core::kDiceFaceCount);
    if (tt != nullptr) {
        tt->store(state, depth, value);
    }
    return value;
}

core::Move choose_expectiminimax(const core::GameState& state, int max_depth,
                                 const NtupleWeights* ntuple, bool use_tt) {
    std::optional<TranspositionTable> table;
    if (use_tt) {
        table.emplace();
    }
    TranspositionTable* tt = table.has_value() ? &*table : nullptr;

    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(state.rules_view());
    if (moves.empty()) {
        throw std::invalid_argument("局面没有合法着法可走");
    }
    if (moves.size() == 1) {
        return moves[0];
    }

    // 根节点行棋方必须取 current_side：Botzone 适配层会把 player1_side 固定为红方。
    const core::Side root = state.current_side;
    const int depth = std::max(1, max_depth);
    double best = -std::numeric_limits<double>::infinity();
    std::vector<core::Move> best_moves;

    for (const core::Move& move : moves) {
        const core::GameState child = core::detail::apply_legal_move_and_settle(state, move);
        double value = 0.0;
        if (child.winner != core::Side::None) {
            value = terminal_value(child.winner, root, depth);
        } else {
            value = search_chance_node(child, depth - 1, root, ntuple, tt);
        }

        if (best_moves.empty() || value > best + kMoveTieEpsilon) {
            best = value;
            best_moves.clear();
            best_moves.push_back(move);
        } else if (value > best - kMoveTieEpsilon) {
            best_moves.push_back(move);
        }
    }

    // 竞速评估只返回胜率，必胜/必败时大量着法同分；统一按同一套同分偏好选一个。
    return pick_tied_move(state, best_moves, root);
}

}  // namespace ai::detail
