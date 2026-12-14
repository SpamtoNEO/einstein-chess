/// @file src/ai/mcts.cpp
/// @brief 带机会节点的蒙特卡洛树搜索。走子用 UCT，掷骰后合并走法完全相同的分支。

#include "mcts.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>

#include "ai_internal.h"
#include "core/dice.h"
#include "core/game_detail.h"
#include "core/rules.h"
#include "expectiminimax.h"
#include "ntuple.h"
#include "race_eval.h"

namespace ai::detail {

namespace {

// 走子和掷骰各占一层。正常模拟按胜负结算，达到上限仍未分胜负才需要估值。
constexpr int kMaxSelectionDepth = 128;
constexpr double kTieTolerance = 1.0e-12;
constexpr std::size_t kRoot = 0;

using DiceFaces = std::bitset<core::kDiceFaceCount>;

struct MctsNode {
    core::GameState state;
    std::size_t parent = kRoot;
    std::vector<std::size_t> children;
    int visits = 0;
    double value = 0.0;        // 根方视角的累计收益
    core::Move move{};         // 从走子节点到这里的着法
    double order_score = 0.0;  // 走子方视角，只用于第一次尝试的排序
    DiceFaces faces;           // 从同一个掷骰节点到这里，实际抽到过的骰面
};

// 追加节点可能使已有引用失效。跨扩容只保留下标，根的父下标指向自己。
using MctsTree = std::vector<MctsNode>;

double position_value(const core::GameState& state, core::Side root, const NtupleWeights* ntuple) {
    return ntuple != nullptr ? ntuple->value(state, root) : evaluate(state, root);
}

// 同一组只需展开一次。保留第一个骰点作为代表，走子后骰点会被清除。
std::size_t add_decision(MctsTree& tree, std::size_t parent, const core::GameState& state,
                         const core::rules::LegalMoveList& moves, core::Side root,
                         const NtupleWeights* ntuple) {
    const std::size_t index = tree.size();
    tree.emplace_back();
    tree[index].state = state;
    tree[index].parent = parent;
    tree[index].children.reserve(moves.size());
    for (const core::Move& move : moves) {
        const std::size_t child = tree.size();
        MctsNode& node = tree.emplace_back();
        node.state = core::detail::apply_legal_move_and_settle(state, move);
        node.parent = index;
        node.move = move;
        const double score = std::clamp(position_value(node.state, root, ntuple), 0.0, 1.0);
        node.order_score = state.current_side == root ? score : 1.0 - score;
        tree[index].children.push_back(child);
    }
    return index;
}

// 先将每个骰面随机抽一遍，之后每次独立均匀抽取。抽的是骰面，合并走法不改变概率。
int draw_face(const MctsTree& tree, std::size_t index, std::mt19937& rng) {
    DiceFaces seen;
    for (const std::size_t group : tree[index].children) {
        seen |= tree[group].faces;
    }
    if (seen.all()) {
        std::uniform_int_distribution<int> pick(1, core::kDiceFaceCount);
        return pick(rng);
    }

    std::array<int, core::kDiceFaceCount> missing{};
    std::size_t count = 0;
    for (std::size_t i = 0; i < seen.size(); ++i) {
        if (!seen[i]) {
            missing[count++] = static_cast<int>(i) + 1;
        }
    }
    std::uniform_int_distribution<std::size_t> pick(0, count - 1);
    return missing[pick(rng)];
}

std::size_t select_chance_child(MctsTree& tree, std::size_t index, core::Side root,
                                const NtupleWeights* ntuple, std::mt19937& rng) {
    const int dice = draw_face(tree, index, rng);
    const std::size_t face = static_cast<std::size_t>(dice - 1);
    for (const std::size_t group : tree[index].children) {
        if (tree[group].faces[face]) {
            return group;
        }
    }

    core::GameState state = tree[index].state;
    state.current_dice = dice;
    state.phase = core::Phase::Thinking;
    const auto moves = core::rules::collect_legal_moves(state.rules_view());
    // 只在同一个掷骰节点下比较完整、有序的走法列表。部分重叠的两组仍各自统计。
    for (const std::size_t group : tree[index].children) {
        const auto& children = tree[group].children;
        if (std::equal(moves.begin(), moves.end(), children.begin(), children.end(),
                       [&](const core::Move& move, std::size_t child) {
                           return move == tree[child].move;
                       })) {
            tree[group].faces.set(face);
            return group;
        }
    }

    const std::size_t group = add_decision(tree, index, state, moves, root, ntuple);
    tree[group].faces.set(face);
    tree[index].children.push_back(group);
    return group;
}

std::size_t select_decision_child(const MctsTree& tree, std::size_t index, core::Side root,
                                  double exploration, std::mt19937& rng) {
    const MctsNode& node = tree[index];
    std::array<std::size_t, core::rules::kMaxLegalMoves> ties{};
    std::size_t count = 0;
    // 先试完所有走法，静态分为零的走法也有机会。此后探索奖励只与访问次数有关。
    if (static_cast<std::size_t>(node.visits) < node.children.size()) {
        double top = 0.0;
        for (const std::size_t child : node.children) {
            if (tree[child].visits == 0) {
                top = std::max(top, tree[child].order_score);
            }
        }
        for (const std::size_t child : node.children) {
            if (tree[child].visits == 0 && tree[child].order_score >= top - kTieTolerance) {
                ties[count++] = child;
            }
        }
    } else {
        const double log_parent = std::log(static_cast<double>(node.visits));
        double best = -std::numeric_limits<double>::infinity();
        for (const std::size_t child : node.children) {
            const MctsNode& candidate = tree[child];
            const double mean = candidate.value / candidate.visits;
            const double bonus = exploration * std::sqrt(log_parent / candidate.visits);
            const double score = (node.state.current_side == root ? mean : -mean) + bonus;
            if (score > best + kTieTolerance) {
                best = score;
                count = 1;
                ties[0] = child;
            } else if (score > best - kTieTolerance) {
                ties[count++] = child;
            }
        }
    }
    std::uniform_int_distribution<std::size_t> pick(0, count - 1);
    return ties[pick(rng)];
}

double evaluate_leaf(const core::GameState& state, core::Side root, int depth,
                     const NtupleWeights* ntuple) {
    if (state.winner != core::Side::None) {
        return state.winner == root ? 1.0 : 0.0;
    }
    if (depth <= 0) {
        return position_value(state, root, ntuple);
    }
    if (state.current_dice.has_value()) {
        return search_move_node(state, depth, root, ntuple);
    }
    return search_chance_node(state, depth, root, ntuple);
}

// 最终选步不再加探索奖励。同访问次数比较平均收益，再相同则保留生成顺序。
core::Move most_visited_move(const MctsTree& tree) {
    core::Move best{};
    int best_visits = 0;
    double best_value = 0.0;
    for (const std::size_t child : tree[kRoot].children) {
        const MctsNode& candidate = tree[child];
        if (candidate.visits == 0) {
            continue;
        }
        const double mean = candidate.value / candidate.visits;
        if (candidate.visits > best_visits ||
            (candidate.visits == best_visits && mean > best_value + kTieTolerance)) {
            best = candidate.move;
            best_visits = candidate.visits;
            best_value = mean;
        }
    }
    return best;
}

}  // namespace

core::Move choose_mcts(const core::GameState& state, const MctsConfig& config,
                       const NtupleWeights* ntuple) {
    const auto moves = core::rules::collect_legal_moves(state.rules_view());
    if (moves.empty()) {
        throw std::invalid_argument("局面没有合法着法可走");
    }
    if (moves.size() == 1) {
        return moves[0];
    }

    const core::Side root = state.current_side;
    // 能立即进角或吃光对方时，不把必胜着交给抽样决定。
    for (const core::Move& move : moves) {
        if (core::detail::apply_legal_move_and_settle(state, move).winner == root) {
            return move;
        }
    }

    const int playouts = std::max(1, config.playouts);
    std::mt19937 rng = make_engine(state);
    MctsTree tree;
    // 按每次模拟新增若干节点预留，实际用量随局面变化，允许继续扩容。
    tree.reserve(static_cast<std::size_t>(playouts) * 8U);
    add_decision(tree, kRoot, state, moves, root, ntuple);

    for (int playout = 0; playout < playouts; ++playout) {
        std::size_t index = kRoot;
        for (int depth = 0; depth < kMaxSelectionDepth; ++depth) {
            const core::Phase phase = tree[index].state.phase;
            if (phase == core::Phase::GameOver) {
                break;
            }
            if (phase == core::Phase::Thinking) {
                index = select_decision_child(tree, index, root, config.exploration, rng);
            } else {
                index = select_chance_child(tree, index, root, ntuple, rng);
            }
        }

        const double value =
            evaluate_leaf(tree[index].state, root, config.leaf_search_depth, ntuple);
        for (;;) {
            MctsNode& node = tree[index];
            ++node.visits;
            node.value += value;
            if (index == kRoot) {
                break;
            }
            index = node.parent;
        }
    }
    return most_visited_move(tree);
}

}  // namespace ai::detail
