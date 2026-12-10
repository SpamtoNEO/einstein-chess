/// @file src/ai/baseline.cpp
/// @brief 一层基线的实现：随机、贪婪与防守。

#include "ai/baseline.h"

#include <cstddef>
#include <random>
#include <stdexcept>

#include "ai/ai_internal.h"
#include "ai/race_eval.h"
#include "core/board.h"
#include "core/rules.h"

namespace ai::detail {
namespace {

core::Side opponent_of(core::Side side) {
    return side == core::Side::Red ? core::Side::Blue : core::Side::Red;
}

/// @brief 某一方离目标角最近的那枚子，防守策略用它判断“领跑子会不会被吃”。
struct Leader {
    bool found = false;
    core::Pos pos{};
    int distance = 99;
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

/// @brief 对手在六个骰面上“能立刻赢”与“能吃掉我方领跑子”的面数。
struct Threat {
    int win_faces = 0;
    int capture_faces = 0;
};

Threat count_threats(const core::Board& board, core::Side opp, const Leader& leader) {
    Threat threat;
    for (int dice = 1; dice <= 6; ++dice) {
        const core::rules::RulesView view{board, opp, dice};
        const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(view);
        bool win = false;
        bool capture = false;
        for (std::size_t i = 0; i < moves.size(); ++i) {
            if (distance_to_goal(moves[i].to, opp) == 0) {
                win = true;
            }
            if (leader.found && moves[i].to == leader.pos) {
                capture = true;
            }
        }
        threat.win_faces += win ? 1 : 0;
        threat.capture_faces += capture ? 1 : 0;
    }
    return threat;
}

/// @brief 把一步棋落到副本棋盘上，得到“轮到对手、骰点未知”的局面。
///
/// `apply_move` 要求传入的 `RulesView` 引用的就是被改写的棋盘，所以先复制局面，
/// 再用副本自己的棋盘构造视图。
core::GameState child_after(const core::GameState& state, const core::Move& move) {
    core::GameState child = state;
    const core::rules::RulesView view{child.board, child.current_side,
                                      child.current_dice.value_or(0)};
    core::rules::apply_move(child.board, view, move);
    child.current_side = opponent_of(state.current_side);
    child.current_dice.reset();
    return child;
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
    const core::Side opp = opponent_of(me);
    double best_value = -1.0;
    core::Move best_move = moves[0];
    for (std::size_t i = 0; i < moves.size(); ++i) {
        // 能一步进角就直接走，不让竞速表去近似一个已经结束的局面。
        if (distance_to_goal(moves[i].to, me) == 0) {
            return moves[i];
        }
        const core::GameState child = child_after(state, moves[i]);
        // 吃光对手同样立刻结束：竞速表不含吃子，看不到这类胜利。
        if (child.board.count_pieces(opp) == 0) {
            return moves[i];
        }
        const double value = 1.0 - win_rate(child, child.current_side);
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
    const core::Side opp = opponent_of(me);
    int best_cost = 1 << 30;
    core::Move best_move = moves[0];
    for (std::size_t i = 0; i < moves.size(); ++i) {
        const core::GameState after_state = child_after(state, moves[i]);
        // 吃光对手直接获胜；竞速表只算谁先到角，看不出这类胜利。
        if (after_state.board.count_pieces(opp) == 0) {
            return moves[i];
        }
        const Leader leader = leader_of(after_state.board, me);
        const Threat threat = count_threats(after_state.board, opp, leader);
        // 权重让“对手能赢”压过一切，“能吃领跑子”压过推进距离。
        int cost = threat.win_faces * 1000 + threat.capture_faces * 50;
        if (distance_to_goal(moves[i].to, me) == 0) {
            cost -= 100000;
        }
        if (leader.found) {
            cost += leader.distance;
        }
        if (cost < best_cost) {
            best_cost = cost;
            best_move = moves[i];
        }
    }
    return best_move;
}

}  // namespace ai::detail
