/// @file src/ai/baseline.cpp
/// @brief 一层基线的实现：随机、贪婪与防守。

#include "ai/baseline.h"

#include <cstddef>
#include <optional>
#include <random>
#include <stdexcept>
#include <tuple>

#include "ai/ai_internal.h"
#include "ai/race_eval.h"
#include "core/board.h"
#include "core/dice.h"
#include "core/game_detail.h"
#include "core/rules.h"

namespace ai::detail {
namespace {

/// @brief 某一方离目标角最近的那枚子，防守策略用它判断“领跑子会不会被吃”。
struct Leader {
    bool found = false;
    core::Pos pos{};
    int distance = static_cast<int>(core::Board::kSize);
};

Leader leader_of(const core::Board& board, core::Side side) {
    Leader info;
    for (std::size_t y = 0; y < core::Board::kSize; ++y) {
        for (std::size_t x = 0; x < core::Board::kSize; ++x) {
            const core::Piece piece = board.at({x, y});
            if (piece.side != side) {
                continue;
            }
            const int distance = distance_to_goal({x, y}, side);
            if (distance < info.distance) {
                info.found = true;
                info.distance = distance;
                info.pos = {x, y};
            }
        }
    }
    return info;
}

/// @brief 对手能进角、能吃掉我方领跑子的骰面数。
struct Threat {
    int goal_faces = 0;
    int capture_faces = 0;
};

Threat count_threats(const core::Board& board, core::Side opp, const Leader& leader) {
    Threat threat;
    for (int dice = 1; dice <= core::kDiceFaceCount; ++dice) {
        const core::rules::RulesView view{board, opp, dice};
        const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(view);
        bool can_reach_goal = false;
        bool capture = false;
        for (std::size_t i = 0; i < moves.size(); ++i) {
            if (distance_to_goal(moves[i].to, opp) == 0) {
                can_reach_goal = true;
            }
            if (leader.found && moves[i].to == leader.pos) {
                capture = true;
            }
        }
        threat.goal_faces += can_reach_goal ? 1 : 0;
        threat.capture_faces += capture ? 1 : 0;
    }
    return threat;
}

}  // namespace

// 随机档的走子策略：在全部合法着法中均匀随机挑一步。
// 合法着法枚举交给 core::rules，换实现也不会产生非法着法。
core::Move choose_random_move(const core::GameState& state) {
    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(state.rules_view());
    if (moves.empty()) {
        throw std::invalid_argument("局面没有合法着法可走");
    }
    std::mt19937 gen = make_engine(state);
    std::uniform_int_distribution<std::size_t> dist(0, moves.size() - 1);
    return moves[dist(gen)];
}

core::Move choose_greedy_move(const core::GameState& state) {
    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(state.rules_view());
    if (moves.empty()) {
        throw std::invalid_argument("局面没有合法着法可走");
    }
    if (moves.size() == 1) {
        return moves[0];
    }
    const core::Side me = state.current_side;
    double best_value = -1.0;
    core::Move best_move = moves[0];
    for (std::size_t i = 0; i < moves.size(); ++i) {
        const auto child = core::detail::apply_legal_move_and_settle(state, moves[i]);
        if (child.winner == me) {
            return moves[i];
        }
        const double value = win_rate(child, me);
        if (value > best_value) {
            best_value = value;
            best_move = moves[i];
        }
    }
    return best_move;
}

core::Move choose_defense_move(const core::GameState& state) {
    const core::rules::RulesView view = state.rules_view();
    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(view);
    if (moves.empty()) {
        throw std::invalid_argument("局面没有合法着法可走");
    }
    const core::Side me = state.current_side;
    const core::Side opp = core::opposite_side(me);
    std::optional<std::tuple<bool, int, int, int>> best_cost;
    core::Move best_move = moves[0];
    for (std::size_t i = 0; i < moves.size(); ++i) {
        const auto after_state = core::detail::apply_legal_move_and_settle(state, moves[i]);
        // 同时存在两种获胜方式时，优先吃光对手。
        if (after_state.winner == me && after_state.board.count_pieces(opp) == 0) {
            return moves[i];
        }
        const Leader leader = leader_of(after_state.board, me);
        const Threat threat = count_threats(after_state.board, opp, leader);
        // 从左到右依次比较。能进角获胜时，优先于任何防守选择。
        const auto cost = std::make_tuple(after_state.winner != me, threat.goal_faces,
                                          threat.capture_faces, leader.distance);
        if (!best_cost || cost < *best_cost) {
            best_cost = cost;
            best_move = moves[i];
        }
    }
    return best_move;
}

}  // namespace ai::detail
