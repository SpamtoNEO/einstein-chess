/// @file src/ai/graph.cpp
/// @brief 有界可达状态图上的反向归纳。
///
/// 同一棋盘、同一行棋方下，可选棋子相同的骰面共用一个决策节点。
/// 按广度优先展开到节点上限，再从边界向根回传当前行棋方的胜率。

#include "graph.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <queue>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ai_internal.h"
#include "core/board.h"
#include "core/dice.h"
#include "core/game.h"
#include "core/game_detail.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "fnv1a.h"
#include "ntuple.h"
#include "race_eval.h"

namespace ai::detail {

namespace {

constexpr std::size_t kPieceSetCount = 1U << core::Board::kPiecesPerSide;
using DiceGroups = std::array<std::size_t, core::kDiceFaceCount>;

constexpr unsigned piece_bit(int id) {
    return 1U << (id - 1);
}

// 每个编号占一位。按存活编号查表，得到各骰面所在组的第一个下标。
const auto kDiceGroups = [] {
    std::array<DiceGroups, kPieceSetCount> groups{};
    for (std::size_t alive = 1; alive < groups.size(); ++alive) {
        std::array<std::size_t, kPieceSetCount> first_slot{};
        first_slot.fill(core::kDiceFaceCount);
        const auto is_alive = [alive](int id) { return (alive & piece_bit(id)) != 0; };
        for (int dice = 1; dice <= core::kDiceFaceCount; ++dice) {
            const auto slot = static_cast<std::size_t>(dice - 1);
            unsigned choices = 0;
            for (int id : core::rules::selectable_ids_for(dice, is_alive)) {
                if (id > 0) {
                    choices |= piece_bit(id);
                }
            }
            first_slot[choices] = std::min(first_slot[choices], slot);
            groups[alive][slot] = first_slot[choices];
        }
    }
    return groups;
}();

const DiceGroups& dice_groups(const core::GameState& state) {
    unsigned alive = 0;
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const auto& piece = state.board.at({x, y});
            if (piece.side == state.current_side) {
                alive |= piece_bit(piece.id);
            }
        }
    }
    return kDiceGroups[alive];
}

/// @brief 决策局面的紧凑键；不包含 player1_side，因为它不影响走子与估值。
struct StateKey {
    std::array<std::uint8_t, core::Board::kCellCount> cells{};
    std::uint8_t side = 0;
    std::uint8_t dice = 0;
};

/// @brief 比较两个紧凑局面键。
inline bool operator==(const StateKey& a, const StateKey& b) noexcept {
    return a.cells == b.cells && a.side == b.side && a.dice == b.dice;
}

/// @brief 枚举与棋盘结构的哈希；混合所有格子和行棋信息。
struct StateKeyHash {
    std::size_t operator()(const StateKey& key) const noexcept {
        detail::Fnv1a64 hasher;
        hasher.update(key.cells.data(), key.cells.size());
        hasher.update(key.side);
        hasher.update(key.dice);
        return static_cast<std::size_t>(hasher.value());
    }
};

/// @brief 一个着法对应的六个骰点结果。
///
/// `children[d] >= 0` 时使用对应节点的对手胜率。其余骰面共用走完这步后的
/// 对手胜率 `boundary`，由终局、四子表或静态评估给出。
struct MoveEdge {
    core::Move move{};
    std::array<int, core::kDiceFaceCount> children{};
    double boundary = 0.0;
};

/// @brief 图节点。
struct GraphNode {
    core::GameState state;        ///< 决策局面
    endgame::Probe probe;         ///< 此局面剩余的棋子数，关表时留空
    bool expanded = false;        ///< 是否已生成全部着法
    std::vector<MoveEdge> edges;  ///< 合法着法及其骰点结果
    double value = 0.0;           ///< 当前行棋方胜率
};

StateKey make_key(const core::GameState& state) {
    StateKey key;
    std::size_t index = 0;
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            key.cells[index++] = detail::cell_code(state.board.at({x, y}));
        }
    }
    key.side = static_cast<std::uint8_t>(state.current_side);
    key.dice = static_cast<std::uint8_t>(state.current_dice.value_or(0));
    return key;
}

/// @brief 边界局面的当前行棋方胜率。
double static_value(const core::GameState& state, const NtupleWeights* ntuple) {
    if (state.current_side == core::Side::None) {
        return 0.5;
    }
    return ntuple != nullptr ? ntuple->value(state, state.current_side)
                             : evaluate(state, state.current_side);
}

/// @brief 向图里加节点；已存在返回旧下标，节点预算用尽返回 -1。
int add_node(const core::GameState& state, endgame::Probe probe, std::size_t budget,
             std::vector<GraphNode>& nodes,
             std::unordered_map<StateKey, int, StateKeyHash>& index) {
    const StateKey key = make_key(state);
    const auto found = index.find(key);
    if (found != index.end()) {
        return found->second;
    }
    if (nodes.size() >= budget) {
        return -1;
    }
    const int id = static_cast<int>(nodes.size());
    GraphNode node;
    node.state = state;
    node.probe = probe;
    nodes.push_back(std::move(node));
    index.emplace(key, id);
    return id;
}

/// @brief 从根局面展开有界图；超出预算的边写入静态边界值。
void build_graph(const core::GameState& root, endgame::Probe probe, std::size_t budget,
                 const NtupleWeights* ntuple, std::vector<GraphNode>& nodes,
                 std::unordered_map<StateKey, int, StateKeyHash>& index,
                 const std::atomic_bool* cancelled) {
    nodes.clear();
    index.clear();
    // 预算可配置到 200 万；按预算一次性 reserve 会提前吃掉大块内存。
    // 先给常用规模的上限，超出时交给 vector 自己增长。
    const std::size_t reserve_hint = std::min<std::size_t>(budget, 100'000);
    nodes.reserve(reserve_hint);
    index.reserve(reserve_hint);

    const int root_index = add_node(root, probe, budget, nodes, index);
    if (root_index < 0) {
        return;
    }

    std::queue<int> pending;
    pending.push(root_index);
    while (!pending.empty()) {
        check_cancelled(cancelled);
        const int node_index = pending.front();
        pending.pop();
        if (nodes[static_cast<std::size_t>(node_index)].expanded) {
            continue;
        }

        nodes[static_cast<std::size_t>(node_index)].expanded = true;
        const core::GameState state = nodes[static_cast<std::size_t>(node_index)].state;
        const auto parent_probe = nodes[static_cast<std::size_t>(node_index)].probe;
        const core::rules::LegalMoveList moves =
            core::rules::collect_legal_moves(state.rules_view());
        std::vector<MoveEdge> edges;
        edges.reserve(moves.size());

        for (const core::Move& move : moves) {
            MoveEdge edge;
            edge.move = move;
            const core::GameState child = core::detail::apply_legal_move_and_settle(state, move);
            const auto child_probe = parent_probe.after(state.board, move);
            if (child.winner != core::Side::None || child_probe.covered()) {
                // 边界值始终按对手视角保存。查表已对骰点取平均，无需再生成六个节点。
                edge.boundary = child.winner == core::Side::None
                                    ? endgame::table().win_rate(child, child.current_side)
                                    : (child.winner == state.current_side ? 0.0 : 1.0);
                edge.children.fill(-1);
                edges.push_back(edge);
                continue;
            }

            bool needs_estimate = false;
            const auto& groups = dice_groups(child);
            for (int dice = 1; dice <= core::kDiceFaceCount; ++dice) {
                const auto slot = static_cast<std::size_t>(dice - 1);
                // 回传时仍逐面取平均，同组骰面各占一份概率。
                if (groups[slot] != slot) {
                    edge.children[slot] = edge.children[groups[slot]];
                    continue;
                }
                core::GameState with_dice = child;
                with_dice.current_dice = dice;
                with_dice.phase = core::Phase::Thinking;
                const int child_index = add_node(with_dice, child_probe, budget, nodes, index);
                edge.children[slot] = child_index;
                if (child_index < 0) {
                    needs_estimate = true;
                } else {
                    pending.push(child_index);
                }
            }
            // 竞速表和 n-tuple 都不看骰点。预算耗尽后仍要逐组查找图中已有的节点。
            if (needs_estimate) {
                edge.boundary = static_value(child, ntuple);
            }
            edges.push_back(edge);
        }

        nodes[static_cast<std::size_t>(node_index)].edges = std::move(edges);
    }
}

/// @brief 计算节点值；图是 DAG，用记忆化递归避免显式拓扑排序。
double compute_value(int index, std::vector<GraphNode>& nodes, std::vector<double>& values,
                     const NtupleWeights* ntuple, const std::atomic_bool* cancelled) {
    const std::size_t slot = static_cast<std::size_t>(index);
    if (!std::isnan(values[slot])) {
        return values[slot];
    }

    check_cancelled(cancelled);
    GraphNode& node = nodes[slot];
    if (!node.expanded || node.edges.empty()) {
        node.value = static_value(node.state, ntuple);
        values[slot] = node.value;
        return node.value;
    }

    double best = -std::numeric_limits<double>::infinity();
    for (const MoveEdge& edge : node.edges) {
        double sum = 0.0;
        for (int dice = 0; dice < core::kDiceFaceCount; ++dice) {
            const std::size_t dice_slot = static_cast<std::size_t>(dice);
            const int child_index = edge.children[dice_slot];
            const double opponent_win =
                child_index >= 0 ? compute_value(child_index, nodes, values, ntuple, cancelled)
                                 : edge.boundary;
            sum += 1.0 - opponent_win;
        }
        best = std::max(best, sum / static_cast<double>(core::kDiceFaceCount));
    }

    node.value = best;
    values[slot] = best;
    return best;
}

/// @brief 根着法的胜率：对六个骰点的“当前方胜率”取平均。
double move_value(const MoveEdge& edge, std::vector<GraphNode>& nodes, std::vector<double>& values,
                  const NtupleWeights* ntuple, const std::atomic_bool* cancelled) {
    double sum = 0.0;
    for (int dice = 0; dice < core::kDiceFaceCount; ++dice) {
        const std::size_t dice_slot = static_cast<std::size_t>(dice);
        const int child_index = edge.children[dice_slot];
        const double opponent_win =
            child_index >= 0 ? compute_value(child_index, nodes, values, ntuple, cancelled)
                             : edge.boundary;
        sum += 1.0 - opponent_win;
    }
    return sum / static_cast<double>(core::kDiceFaceCount);
}

}  // namespace

core::Move choose_graph(const core::GameState& state, const GraphConfig& config,
                        const NtupleWeights* ntuple, endgame::Probe probe,
                        const std::atomic_bool* cancelled) {
    check_cancelled(cancelled);
    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(state.rules_view());
    if (const auto move = direct_move(state, moves)) {
        return *move;
    }

    const int max_nodes = std::clamp(config.max_nodes, 1, kMaxGraphNodes);
    const std::size_t budget = static_cast<std::size_t>(max_nodes);

    std::vector<GraphNode> nodes;
    std::unordered_map<StateKey, int, StateKeyHash> index;
    build_graph(state, probe, budget, ntuple, nodes, index, cancelled);
    if (nodes.empty()) {
        return moves[0];
    }

    std::vector<double> values(nodes.size(), std::numeric_limits<double>::quiet_NaN());
    const GraphNode& root = nodes.front();
    if (root.edges.empty()) {
        return moves[0];
    }

    std::vector<ScoredMove> scores;
    scores.reserve(root.edges.size());
    for (const MoveEdge& edge : root.edges) {
        scores.push_back({edge.move, move_value(edge, nodes, values, ntuple, cancelled)});
    }
    return pick_best_move(state, scores);
}

}  // namespace ai::detail
