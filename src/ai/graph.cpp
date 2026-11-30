/// @file src/ai/graph.cpp
/// @brief 有界可达状态图上的反向归纳。
///
/// 节点是“棋盘 + 行棋方 + 当前骰点”的决策局面；走一步后对 1..kDiceFaceCount 点分别生成子节点，
/// 节点值定义为“当前行棋方的胜率”。图按走子顺序展开，达到节点预算后用竞速表或
/// n-tuple 估值截断，再从叶子向根回传。预算按节点数而不是墙钟，保证可复现。

#include "graph.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <random>
#include <stdexcept>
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
#include "ntuple.h"
#include "race_eval.h"

namespace ai::detail {

namespace {

constexpr int kDiceFaces = core::kDiceFaceCount;

constexpr double kTieEpsilon = 1.0e-9;

/// @brief 单格编码：0 空，1~6 红方 1~6，7~12 蓝方 1~6。
using CellCode = std::uint8_t;

/// @brief 决策局面的紧凑键；不包含 player1_side，因为它不影响走子与估值。
struct StateKey {
    std::array<CellCode, core::Board::kCellCount> cells{};
    CellCode side = 0;
    CellCode dice = 0;

    bool operator==(const StateKey& other) const noexcept {
        return cells == other.cells && side == other.side && dice == other.dice;
    }
};

/// @brief 枚举与棋盘结构的哈希；混合所有格子和行棋信息。
struct StateKeyHash {
    std::size_t operator()(const StateKey& key) const noexcept {
        std::size_t hash = 1469598103934665603ULL;
        const auto mix = [&hash](std::uint64_t value) {
            hash ^= static_cast<std::size_t>(value);
            hash *= 1099511628211ULL;
        };
        for (const CellCode code : key.cells) {
            mix(code);
        }
        mix(key.side);
        mix(key.dice);
        return hash;
    }
};

/// @brief 一个着法对应的六个骰点结果。
///
/// `children[d] >= 0` 时使用图节点值；为 -1 时使用 `boundary[d]`，后者是
/// “走完该着法后，轮到对手时对手的胜率”。终局也走 `boundary`。
struct MoveEdge {
    core::Move move{};
    std::array<int, kDiceFaces> children{};
    std::array<float, kDiceFaces> boundary{};
};

/// @brief 图节点。
struct GraphNode {
    core::GameState state;        ///< 决策局面
    bool expanded = false;        ///< 是否已生成全部着法
    std::vector<MoveEdge> edges;  ///< 合法着法及其骰点结果
    double value = 0.0;           ///< 当前行棋方胜率
};

/// @brief 把单格编码成 0 空、己方 id、对方 id+6。
CellCode cell_code(const core::Piece& piece) noexcept {
    if (piece.side == core::Side::Red) {
        return static_cast<CellCode>(piece.id);
    }
    if (piece.side == core::Side::Blue) {
        return static_cast<CellCode>(piece.id + core::Board::kChessCount);
    }
    return 0;
}

StateKey make_key(const core::GameState& state) {
    StateKey key;
    std::size_t index = 0;
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            key.cells[index] = cell_code(state.board.at({x, y}));
            ++index;
        }
    }
    key.side = static_cast<CellCode>(state.current_side);
    key.dice = static_cast<CellCode>(state.current_dice.value_or(0));
    return key;
}

// Player1/Player2 的归属由 player1_side 决定，不能假设红方一定是 Player1。
// 这段映射与 core::Game::roll_dice 保持一致；改 core 的阶段规则时必须同步。
core::Phase thinking_phase_for(const core::GameState& state) {
    if (state.current_side == core::Side::None) {
        return state.phase;
    }
    return state.current_side == state.player1_side ? core::Phase::Player1Thinking
                                                    : core::Phase::Player2Thinking;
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
int add_node(const core::GameState& state, std::size_t budget, std::vector<GraphNode>& nodes,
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
    nodes.push_back(std::move(node));
    index.emplace(key, id);
    return id;
}

/// @brief 从根局面展开有界图；超出预算的边写入静态边界值。
void build_graph(const core::GameState& root, std::size_t budget, const NtupleWeights* ntuple,
                 std::vector<GraphNode>& nodes,
                 std::unordered_map<StateKey, int, StateKeyHash>& index) {
    nodes.clear();
    index.clear();
    nodes.reserve(budget);
    index.reserve(budget);

    const int root_index = add_node(root, budget, nodes, index);
    if (root_index < 0) {
        return;
    }

    std::vector<int> pending;
    pending.push_back(root_index);
    while (!pending.empty()) {
        const int node_index = pending.back();
        pending.pop_back();
        if (nodes[static_cast<std::size_t>(node_index)].expanded) {
            continue;
        }

        nodes[static_cast<std::size_t>(node_index)].expanded = true;
        const core::GameState state = nodes[static_cast<std::size_t>(node_index)].state;
        const core::rules::LegalMoveList moves =
            core::rules::collect_legal_moves(state.rules_view());
        std::vector<MoveEdge> edges;
        edges.reserve(moves.size());

        for (const core::Move& move : moves) {
            MoveEdge edge;
            edge.move = move;
            const core::GameState child = core::detail::apply_legal_move_and_settle(state, move);
            if (child.winner != core::Side::None) {
                // 终局没有下一个行棋方；对手胜率取 0（当前方赢）或 1（当前方输）。
                const double opponent_win = child.winner == state.current_side ? 0.0 : 1.0;
                edge.boundary.fill(static_cast<float>(opponent_win));
                edge.children.fill(-1);
                edges.push_back(edge);
                continue;
            }

            for (int dice = 1; dice <= kDiceFaces; ++dice) {
                core::GameState with_dice = child;
                with_dice.current_dice = dice;
                with_dice.phase = thinking_phase_for(with_dice);
                const int child_index = add_node(with_dice, budget, nodes, index);
                const std::size_t slot = static_cast<std::size_t>(dice - 1);
                edge.children[slot] = child_index;
                if (child_index < 0) {
                    edge.boundary[slot] = static_cast<float>(static_value(with_dice, ntuple));
                } else {
                    pending.push_back(child_index);
                }
            }
            edges.push_back(edge);
        }

        nodes[static_cast<std::size_t>(node_index)].edges = std::move(edges);
    }
}

/// @brief 计算节点值；图是 DAG，用记忆化递归避免显式拓扑排序。
double compute_value(int index, std::vector<GraphNode>& nodes, std::vector<double>& values,
                     const NtupleWeights* ntuple) {
    const std::size_t slot = static_cast<std::size_t>(index);
    if (!std::isnan(values[slot])) {
        return values[slot];
    }

    GraphNode& node = nodes[slot];
    if (!node.expanded || node.edges.empty()) {
        node.value = static_value(node.state, ntuple);
        values[slot] = node.value;
        return node.value;
    }

    double best = -std::numeric_limits<double>::infinity();
    for (const MoveEdge& edge : node.edges) {
        double sum = 0.0;
        for (int dice = 0; dice < kDiceFaces; ++dice) {
            const std::size_t dice_slot = static_cast<std::size_t>(dice);
            const int child_index = edge.children[dice_slot];
            const double opponent_win = child_index >= 0
                                            ? compute_value(child_index, nodes, values, ntuple)
                                            : static_cast<double>(edge.boundary[dice_slot]);
            sum += 1.0 - opponent_win;
        }
        best = std::max(best, sum / static_cast<double>(kDiceFaces));
    }

    node.value = best;
    values[slot] = best;
    return best;
}

/// @brief 根着法的胜率：对六个骰点的“当前方胜率”取平均。
double move_value(const GraphNode& node, const MoveEdge& edge, std::vector<GraphNode>& nodes,
                  std::vector<double>& values, const NtupleWeights* ntuple) {
    double sum = 0.0;
    for (int dice = 0; dice < kDiceFaces; ++dice) {
        const std::size_t dice_slot = static_cast<std::size_t>(dice);
        const int child_index = edge.children[dice_slot];
        const double opponent_win = child_index >= 0
                                        ? compute_value(child_index, nodes, values, ntuple)
                                        : static_cast<double>(edge.boundary[dice_slot]);
        sum += 1.0 - opponent_win;
    }
    static_cast<void>(node);
    return sum / static_cast<double>(kDiceFaces);
}

}  // namespace

core::Move choose_graph(const core::GameState& state, const GraphConfig& config,
                        const NtupleWeights* ntuple) {
    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(state.rules_view());
    if (moves.empty()) {
        throw std::invalid_argument("局面没有合法着法可走");
    }
    if (moves.size() == 1) {
        return moves[0];
    }

    const int max_nodes = std::clamp(config.max_nodes, 1, 2000000);
    const std::size_t budget = static_cast<std::size_t>(max_nodes);

    std::vector<GraphNode> nodes;
    std::unordered_map<StateKey, int, StateKeyHash> index;
    build_graph(state, budget, ntuple, nodes, index);
    if (nodes.empty()) {
        return moves[0];
    }

    std::vector<double> values(nodes.size(), std::numeric_limits<double>::quiet_NaN());
    const GraphNode& root = nodes.front();
    if (root.edges.empty()) {
        return moves[0];
    }

    double best = -std::numeric_limits<double>::infinity();
    std::vector<core::Move> best_moves;
    for (const MoveEdge& edge : root.edges) {
        const double value = move_value(root, edge, nodes, values, ntuple);
        if (best_moves.empty() || value > best + kTieEpsilon) {
            best = value;
            best_moves.clear();
            best_moves.push_back(edge.move);
        } else if (value > best - kTieEpsilon) {
            best_moves.push_back(edge.move);
        }
    }

    // 与 Expectiminimax 保持同一套同分处理：先推进，再斜向，最后才随机。
    int best_distance = std::numeric_limits<int>::max();
    for (const core::Move& move : best_moves) {
        best_distance = std::min(best_distance, distance_to_goal(move.to, state.current_side));
    }
    std::vector<core::Move> closest;
    for (const core::Move& move : best_moves) {
        if (distance_to_goal(move.to, state.current_side) == best_distance) {
            closest.push_back(move);
        }
    }
    std::vector<core::Move> diagonal;
    for (const core::Move& move : closest) {
        if (move.from.x != move.to.x && move.from.y != move.to.y) {
            diagonal.push_back(move);
        }
    }
    const std::vector<core::Move>& candidates = diagonal.empty() ? closest : diagonal;

    std::mt19937 gen = make_engine(state);
    std::uniform_int_distribution<std::size_t> dist(0, candidates.size() - 1);
    return candidates[dist(gen)];
}

}  // namespace ai::detail
