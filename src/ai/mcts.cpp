/// @file src/ai/mcts.cpp
/// @brief 带机会节点的蒙特卡洛树搜索：PUCT 选子、骰点采样与叶节点修正。
///
/// 决策只消耗固定模拟次数，不读墙钟；随机引擎由“种子 + 局面”构造，因此同一局面
/// 在同一种子与同一配置下给出同一步。

#include "mcts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>

#include "ai_internal.h"
#include "core/dice.h"
#include "core/game.h"
#include "core/game_detail.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "expectiminimax.h"
#include "ntuple.h"
#include "race_eval.h"

namespace ai::detail {

namespace {

constexpr int kDiceFaces = core::kDiceFaceCount;
/// @brief 单次 playout 的选层上限，纯粹是防御性上界。
///
/// 规则下每手至少移动一枚棋子，25 格棋盘不可能走出 128 层；设这个上界只是防止
/// 状态机出 bug 时死循环。走到上界时按"叶子评估"结算，不视为终局。
constexpr int kMaxSelectionDepth = 128;

/// @brief 树节点类型：走子节点按 PUCT 选子，机会节点按骰点采样。
enum class MctsNodeKind { Decision, Chance };

/// @brief 搜索树节点；用下标而不是指针，避免 vector 扩容后指针失效。
struct MctsNode {
    core::GameState state;      ///< 该节点对应的局面
    MctsNodeKind kind;          ///< 走子节点或机会节点
    int parent = -1;            ///< 父节点下标；根为 -1
    core::Move move{};          ///< 从父走子节点到本节点的着法
    int dice = 0;               ///< 从父机会节点到本节点的骰点
    std::vector<int> children;  ///< 子节点下标
    int visits = 0;             ///< 访问次数
    double value = 0.0;         ///< 根方视角的累计收益
    double prior = 0.0;         ///< PUCT 先验概率
    bool expanded = false;      ///< 走子节点是否已生成全部着法
};

/// @brief 节点池；所有引用都通过下标重新获取。
struct MctsTree {
    std::vector<MctsNode> nodes;

    // 注意：push_back 可能扩容，调用后所有节点引用都会失效；跨 add 使用节点时必须
    // 重新用 tree.nodes[index] 获取，不能继续解引用旧引用。
    int add(const core::GameState& state, MctsNodeKind kind, int parent, core::Move move, int dice,
            double prior) {
        MctsNode node;
        node.state = state;
        node.kind = kind;
        node.parent = parent;
        node.move = move;
        node.dice = dice;
        node.prior = prior;
        nodes.push_back(std::move(node));
        return static_cast<int>(nodes.size()) - 1;
    }
};

// Player1/Player2 的归属由 player1_side 决定，不能假设红方一定是 Player1。
// 根方视角的静态价值：有 n-tuple 权重时用学习型评估，否则退回竞速表。
double position_value(const core::GameState& state, core::Side root, const NtupleWeights* ntuple) {
    return ntuple != nullptr ? ntuple->value(state, root) : evaluate(state, root);
}

// 走子节点展开：一次性生成全部合法着法，并按静态评估给每个着法一个先验。
void expand_decision(MctsTree& tree, int index, core::Side root, const NtupleWeights* ntuple) {
    MctsNode& node = tree.nodes[static_cast<std::size_t>(index)];
    if (node.expanded) {
        return;
    }
    node.expanded = true;

    const core::GameState parent = node.state;
    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(parent.rules_view());
    if (moves.empty()) {
        return;
    }

    std::vector<core::GameState> children;
    children.reserve(moves.size());
    std::vector<double> priors;
    priors.reserve(moves.size());
    double prior_sum = 0.0;
    for (const core::Move& move : moves) {
        children.push_back(core::detail::apply_legal_move_and_settle(parent, move));
        // evaluate() 返回根方视角；PUCT 的先验要按“当前选子方”的胜率归一化。
        double prior = std::clamp(position_value(children.back(), root, ntuple), 0.0, 1.0);
        if (node.state.current_side != root) {
            prior = 1.0 - prior;
        }
        priors.push_back(prior);
        prior_sum += prior;
    }

    const double uniform = 1.0 / static_cast<double>(moves.size());
    for (std::size_t i = 0; i < moves.size(); ++i) {
        const double prior = prior_sum > 1.0e-12 ? priors[i] / prior_sum : uniform;
        const int child = tree.add(children[i], MctsNodeKind::Chance, index, moves[i], 0, prior);
        tree.nodes[static_cast<std::size_t>(index)].children.push_back(child);
    }
}

// 机会节点：先补齐尚未出现的骰点，全部出现后按 1/6 采样。返回子节点下标。
int select_chance_child(MctsTree& tree, int index, std::mt19937& rng) {
    const MctsNode& node = tree.nodes[static_cast<std::size_t>(index)];
    const core::GameState parent = node.state;
    if (parent.winner != core::Side::None) {
        return -1;
    }
    std::array<bool, kDiceFaces + 1> seen{};
    for (const int child : node.children) {
        const int dice = tree.nodes[static_cast<std::size_t>(child)].dice;
        if (dice >= 1 && dice <= kDiceFaces) {
            seen[static_cast<std::size_t>(dice)] = true;
        }
    }

    std::array<int, kDiceFaces> missing{};
    int missing_count = 0;
    for (int dice = 1; dice <= kDiceFaces; ++dice) {
        if (!seen[static_cast<std::size_t>(dice)]) {
            missing[static_cast<std::size_t>(missing_count)] = dice;
            ++missing_count;
        }
    }

    if (missing_count > 0) {
        std::uniform_int_distribution<int> pick(0, missing_count - 1);
        const int dice = missing[static_cast<std::size_t>(pick(rng))];
        core::GameState child_state = parent;
        child_state.current_dice = dice;
        child_state.phase =
            core::thinking_phase_for(child_state.current_side, child_state.player1_side);
        const int child = tree.add(child_state, MctsNodeKind::Decision, index, {}, dice, 0.0);
        tree.nodes[static_cast<std::size_t>(index)].children.push_back(child);
        return child;
    }

    std::uniform_int_distribution<int> pick(1, kDiceFaces);
    const int dice = pick(rng);
    for (const int child : node.children) {
        if (tree.nodes[static_cast<std::size_t>(child)].dice == dice) {
            return child;
        }
    }
    return -1;
}

// 走子节点按 PUCT 选择：价值是根方视角，对手节点取负号，先验按当前选子方归一化。
int select_decision_child(const MctsTree& tree, int index, core::Side root, double exploration,
                          std::mt19937& rng) {
    const MctsNode& node = tree.nodes[static_cast<std::size_t>(index)];
    if (node.children.empty()) {
        return -1;
    }

    // 未访问节点也按 PUCT 选：先验高的先展开。纯随机展开会让好着法排到后面，
    // 在小预算下尤其明显（先验来自叶评估，见 expand_decision）。
    std::vector<int> unvisited;
    for (const int child : node.children) {
        if (tree.nodes[static_cast<std::size_t>(child)].visits == 0) {
            unvisited.push_back(child);
        }
    }
    const double log_parent = std::log(static_cast<double>(node.visits) + 1.0);
    if (!unvisited.empty()) {
        const double fpu = node.visits > 0 ? node.value / static_cast<double>(node.visits) : 0.5;
        int best_unvisited = unvisited.front();
        double best_unvisited_score = -std::numeric_limits<double>::infinity();
        for (const int child : unvisited) {
            const MctsNode& candidate = tree.nodes[static_cast<std::size_t>(child)];
            const double score = fpu + exploration * candidate.prior * std::sqrt(log_parent);
            if (score > best_unvisited_score) {
                best_unvisited_score = score;
                best_unvisited = child;
            }
        }
        return best_unvisited;
    }
    int best = -1;
    double best_score = -std::numeric_limits<double>::infinity();
    std::vector<int> ties;
    for (const int child : node.children) {
        const MctsNode& candidate = tree.nodes[static_cast<std::size_t>(child)];
        const double q = candidate.value / static_cast<double>(candidate.visits);
        const double bonus = exploration * candidate.prior * std::sqrt(log_parent) /
                             (1.0 + static_cast<double>(candidate.visits));
        const double score = (node.state.current_side == root ? q : -q) + bonus;
        if (score > best_score + 1.0e-12) {
            best_score = score;
            best = child;
            ties.clear();
            ties.push_back(child);
        } else if (score > best_score - 1.0e-12) {
            ties.push_back(child);
        }
    }
    if (ties.empty()) {
        return best;
    }
    std::uniform_int_distribution<std::size_t> pick(0, ties.size() - 1);
    return ties[pick(rng)];
}

// 叶节点修正：用固定深度 Expectiminimax 代替纯启发式模拟，减少骰序噪声。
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

}  // namespace

core::Move choose_mcts(const core::GameState& state, const MctsConfig& config,
                       const NtupleWeights* ntuple) {
    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(state.rules_view());
    if (moves.empty()) {
        throw std::invalid_argument("局面没有合法着法可走");
    }
    if (moves.size() == 1) {
        return moves[0];
    }

    const core::Side root = state.current_side;
    // 根节点先做一次战术短路：立即获胜（进角或吃光）不交给概率搜索决定。
    for (const core::Move& move : moves) {
        const core::GameState child = core::detail::apply_legal_move_and_settle(state, move);
        if (child.winner == root) {
            return move;
        }
    }

    const int playouts = std::max(1, config.playouts);
    const int leaf_depth = std::max(0, config.leaf_search_depth);
    const double exploration = std::max(0.0, config.exploration);
    std::mt19937 rng = make_engine(state);

    MctsTree tree;
    // 每个 playout 可能新增多个节点（展开着法 + 每层补齐骰点），按 8 倍预估；
    // 仍允许按需增长，避免为极端深度预留过多内存。
    tree.nodes.reserve(static_cast<std::size_t>(playouts) * 8U);
    const int root_index = tree.add(state, MctsNodeKind::Decision, -1, {}, 0, 1.0);

    for (int playout = 0; playout < playouts; ++playout) {
        int index = root_index;
        for (int depth = 0; depth < kMaxSelectionDepth; ++depth) {
            const MctsNode& node = tree.nodes[static_cast<std::size_t>(index)];
            const core::Side winner = node.state.winner;
            const MctsNodeKind kind = node.kind;
            const bool expanded = node.expanded;
            if (winner != core::Side::None) {
                break;
            }
            if (kind == MctsNodeKind::Decision) {
                if (!expanded) {
                    expand_decision(tree, index, root, ntuple);
                }
                const int child = select_decision_child(tree, index, root, exploration, rng);
                if (child < 0) {
                    break;
                }
                index = child;
            } else {
                const int child = select_chance_child(tree, index, rng);
                if (child < 0) {
                    break;
                }
                index = child;
            }
        }

        const core::GameState& leaf = tree.nodes[static_cast<std::size_t>(index)].state;
        const double value = evaluate_leaf(leaf, root, leaf_depth, ntuple);
        for (int i = index; i >= 0; i = tree.nodes[static_cast<std::size_t>(i)].parent) {
            MctsNode& node = tree.nodes[static_cast<std::size_t>(i)];
            ++node.visits;
            node.value += value;
        }
    }

    const MctsNode& root_node = tree.nodes[static_cast<std::size_t>(root_index)];
    int best = -1;
    int best_visits = 0;
    double best_value = -std::numeric_limits<double>::infinity();
    for (const int child : root_node.children) {
        const MctsNode& candidate = tree.nodes[static_cast<std::size_t>(child)];
        if (candidate.visits == 0) {
            continue;
        }
        const double value = candidate.value / static_cast<double>(candidate.visits);
        if (candidate.visits > best_visits ||
            (candidate.visits == best_visits && value > best_value + 1.0e-12)) {
            best = child;
            best_visits = candidate.visits;
            best_value = value;
        }
    }
    if (best < 0) {
        return moves[0];
    }
    return tree.nodes[static_cast<std::size_t>(best)].move;
}

}  // namespace ai::detail
