/// @file src/ai/mcts.cpp
/// @brief 带机会节点的蒙特卡洛树搜索。走子用 UCT，掷骰后合并走法完全相同的分支。

#include "mcts.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory_resource>
#include <random>
#include <tuple>
#include <vector>

#include "ai_internal.h"
#include "core/dice.h"
#include "core/game_detail.h"
#include "core/rules.h"
#include "expectiminimax.h"
#include "ntuple.h"
#include "race_eval.h"

namespace ai::detail {

double mcts_leaf_value(const core::GameState& state, int depth, core::Side root,
                       const NtupleWeights* ntuple, endgame::Probe probe,
                       const std::atomic_bool* cancelled) {
    // 期望搜索会给早胜加分、早败扣分。MCTS 累计的单次收益不能超过胜负两端。
    const double score =
        depth > 0 ? search_move_node(state, depth, root, ntuple, nullptr, probe, cancelled)
                  : (ntuple != nullptr ? ntuple->value(state, root) : evaluate(state, root));
    return std::clamp(score, 0.0, 1.0);
}

namespace {

// 一手包括选步和为下一方掷骰。通常先分出胜负，达到上限才补做估值。
constexpr int kMaxPlies = 64;
using DiceFaces = std::bitset<core::kDiceFaceCount>;

// 树里只记录规则层生成的合法坐标。走棋时还原成 core::Move。
struct StoredMove {
    static_assert(core::Board::kSize - 1 <= std::numeric_limits<std::uint8_t>::max());

    std::uint8_t from_x;
    std::uint8_t from_y;
    std::uint8_t to_x;
    std::uint8_t to_y;

    explicit StoredMove(const core::Move& move)
        : from_x(static_cast<std::uint8_t>(move.from.x)),
          from_y(static_cast<std::uint8_t>(move.from.y)),
          to_x(static_cast<std::uint8_t>(move.to.x)),
          to_y(static_cast<std::uint8_t>(move.to.y)) {
    }

    core::Move unpack() const {
        return {{from_x, from_y}, {to_x, to_y}};
    }
};

struct DecisionNode;

struct MoveBranch {
    StoredMove move;
    int visits = 0;
    double order_score;               // 走子方视角，只用于第一次尝试的排序
    double value = 0.0;               // 根方视角的累计收益
    DecisionNode* replies = nullptr;  // 落子后的骰面分组，最多六组

    MoveBranch(const core::Move& action, double score) : move(action), order_score(score) {
    }
};

struct DecisionNode {
    DiceFaces faces;  // 掷出这些点数时可以走完全相同的一组棋
    int visits = 0;
    int win_index = -1;            // 第一手立即胜着在 moves 中的下标，-1 表示没有
    DecisionNode* next = nullptr;  // 同一走法下的下一组骰面
    std::pmr::vector<MoveBranch> moves;

    explicit DecisionNode(std::pmr::memory_resource* storage) : moves(storage) {
    }
};

// 一次决策的所有节点和走法一起释放。deque 只在尾部追加，已有节点的地址保持不变，
// 因此 replies 和 next 可以直接指向节点。storage 最先声明，最后析构。
struct Search {
    std::pmr::monotonic_buffer_resource storage;
    std::pmr::deque<DecisionNode> nodes{&storage};
    const core::Side root;
    const MctsConfig& config;
    const NtupleWeights* ntuple;
    const std::atomic_bool* cancelled;
    std::mt19937 rng;

    Search(const core::GameState& state, const MctsConfig& options, const NtupleWeights* weights,
           const std::atomic_bool* stop)
        : root(state.current_side),
          config(options),
          ntuple(weights),
          cancelled(stop),
          rng(make_engine(state)) {
    }

    DecisionNode& expand(const core::GameState& state, const core::rules::LegalMoveList& moves);
    DecisionNode& roll_dice(MoveBranch& branch, core::GameState& state);
    double simulate(DecisionNode& node, const core::GameState& state, int remaining,
                    endgame::Probe probe);
};

DecisionNode& Search::expand(const core::GameState& state,
                             const core::rules::LegalMoveList& moves) {
    auto& node = nodes.emplace_back(&storage);
    node.moves.reserve(moves.size());
    for (const core::Move& move : moves) {
        const auto next = core::detail::apply_legal_move_and_settle(state, move);
        if (node.win_index < 0 && next.winner == state.current_side) {
            node.win_index = static_cast<int>(node.moves.size());
        }
        const double score = mcts_leaf_value(next, 0, root, ntuple);
        node.moves.emplace_back(move, state.current_side == root ? score : 1.0 - score);
    }
    return node;
}

// 先将每个骰面随机抽一遍，之后每次独立均匀抽取。抽的是骰面，合并走法不改变概率。
int draw_face(const MoveBranch& branch, std::mt19937& rng) {
    DiceFaces seen;
    for (const auto* group = branch.replies; group != nullptr; group = group->next) {
        seen |= group->faces;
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

DecisionNode& Search::roll_dice(MoveBranch& branch, core::GameState& state) {
    const int dice = draw_face(branch, rng);
    state.current_dice = dice;
    state.phase = core::Phase::Thinking;
    const std::size_t face = static_cast<std::size_t>(dice - 1);
    for (auto* group = branch.replies; group != nullptr; group = group->next) {
        if (group->faces[face]) {
            return *group;
        }
    }

    // 新骰面只和同一局面下完整、有序的走法列表比较。部分重叠的两组仍各自统计。
    const auto moves = core::rules::collect_legal_moves(state.rules_view());
    for (auto* group = branch.replies; group != nullptr; group = group->next) {
        if (std::equal(moves.begin(), moves.end(), group->moves.begin(), group->moves.end(),
                       [](const core::Move& move, const MoveBranch& child) {
                           return move == child.move.unpack();
                       })) {
            group->faces.set(face);
            return *group;
        }
    }

    auto& group = expand(state, moves);
    group.next = branch.replies;
    branch.replies = &group;
    group.faces.set(face);
    return group;
}

MoveBranch& select_move(DecisionNode& node, bool our_turn, double exploration, std::mt19937& rng) {
    // 先试完所有走法，静态分为零的走法也有机会。此后探索奖励只与访问次数有关。
    const bool try_new = static_cast<std::size_t>(node.visits) < node.moves.size();
    const double log_parent = try_new ? 0.0 : std::log(static_cast<double>(node.visits));
    std::array<double, core::rules::kMaxLegalMoves> scores{};
    double best = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < node.moves.size(); ++i) {
        const auto& move = node.moves[i];
        if (try_new) {
            scores[i] =
                move.visits == 0 ? move.order_score : -std::numeric_limits<double>::infinity();
        } else {
            const double mean = move.value / move.visits;
            const double bonus = exploration * std::sqrt(log_parent / move.visits);
            scores[i] = (our_turn ? mean : -mean) + bonus;
        }
        best = std::max(best, scores[i]);
    }

    std::array<MoveBranch*, core::rules::kMaxLegalMoves> ties{};
    std::size_t count = 0;
    for (std::size_t i = 0; i < node.moves.size(); ++i) {
        if (tied_score(scores[i], best)) {
            ties[count++] = &node.moves[i];
        }
    }
    std::uniform_int_distribution<std::size_t> pick(0, count - 1);
    return *ties[pick(rng)];
}

// 局面只随本次模拟前进。树保存走法和统计，递归返回时沿原路累计收益。
double Search::simulate(DecisionNode& node, const core::GameState& state, int remaining,
                        endgame::Probe probe) {
    if (remaining == 0) {
        return mcts_leaf_value(state, config.leaf_search_depth, root, ntuple, probe, cancelled);
    }
    // 双方能直接获胜时都走胜着，累计收益仍从根方看。
    if (node.win_index >= 0) {
        auto& win = node.moves[static_cast<std::size_t>(node.win_index)];
        const double value = state.current_side == root ? 1.0 : 0.0;
        ++win.visits;
        ++node.visits;
        win.value += value;
        return value;
    }
    auto& branch = select_move(node, state.current_side == root, config.exploration, rng);
    const auto move = branch.move.unpack();
    auto next = core::detail::apply_legal_move_and_settle(state, move);
    const auto child_probe = probe.after(state.board, move);
    double value = 0.0;
    if (next.winner != core::Side::None) {
        value = next.winner == root ? 1.0 : 0.0;
    } else if (child_probe.covered()) {
        // 直接回传根方胜率，不再为下一手抽骰子。
        value = endgame::table().win_rate(next, root);
    } else {
        auto& child = roll_dice(branch, next);
        value = simulate(child, next, remaining - 1, child_probe);
    }
    ++node.visits;
    ++branch.visits;
    branch.value += value;
    return value;
}

// 最终选步不再加探索奖励。同访问次数比较平均收益，再相同则保留生成顺序。
core::Move most_visited_move(const DecisionNode& root) {
    // 至少已模拟一次。访问次数相同时，累计收益最高的走法平均收益也最高。
    const auto best = std::max_element(
        root.moves.begin(), root.moves.end(), [](const MoveBranch& a, const MoveBranch& b) {
            return std::tie(a.visits, a.value) < std::tie(b.visits, b.value);
        });
    const double best_mean = best->value / best->visits;
    for (auto it = root.moves.begin(); it != best; ++it) {
        if (it->visits == best->visits && tied_score(it->value / it->visits, best_mean)) {
            return it->move.unpack();
        }
    }
    return best->move.unpack();
}

}  // namespace

core::Move choose_mcts(const core::GameState& state, const MctsConfig& config,
                       const NtupleWeights* ntuple, endgame::Probe probe,
                       const std::atomic_bool* cancelled) {
    check_cancelled(cancelled);
    const auto moves = core::rules::collect_legal_moves(state.rules_view());
    if (const auto move = direct_move(state, moves)) {
        return *move;
    }

    const int playouts = std::max(1, config.playouts);
    Search search(state, config, ntuple, cancelled);
    auto& root_node = search.expand(state, moves);
    for (int playout = 0; playout < playouts; ++playout) {
        check_cancelled(cancelled);
        search.simulate(root_node, state, kMaxPlies, probe);
    }
    return most_visited_move(root_node);
}

}  // namespace ai::detail
