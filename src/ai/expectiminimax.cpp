/// @file src/ai/expectiminimax.cpp
/// @brief Expectiminimax 搜索实现：固定深度，或按节点/墙钟预算的迭代加深。
///
/// 己方选最大值，对方选最小值，掷骰节点取各骰面的平均值。叶节点按配置评估。
/// 搜索只读传入局面，掷骰节点只修改自己的副本。预算行为见 `ExpectiminimaxConfig`。

#include "expectiminimax.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <limits>
#include <optional>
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
#include "piece_positions.h"
#include "race_eval.h"
#include "transposition.h"

namespace ai::detail {

namespace {

// 终局值略高于/低于任何 [0,1] 的胜率，并让"更早获胜/更晚失败"更优。
constexpr double kTerminalDepthBonus = 1.0e-6;

// 取消请求和时钟共用检查间隔，避免在每个节点读取。
constexpr long long kCheckMask = 255;

/// @brief 一次决策内的节点计数与停机条件。
///
/// `aborted` 一旦置位，上层必须丢弃未算完的子树，避免把部分结果当成完整估值。
///
/// 墙钟预算（`deadline`）只在调用方设置时才参与判断，触发时同样置 `aborted`，并额外记下
/// `time_aborted` 供调用方判断这次决策是否被截断。
struct SearchContext {
    TranspositionTable* table = nullptr;
    const std::atomic_bool* cancelled = nullptr;
    long long nodes = 0;         ///< 进入搜索的节点数：节点预算按这个口径计
    long long chance_nodes = 0;  ///< 机会节点数：只做统计，不参与预算
    long long node_budget = 0;   ///< <=0 表示不限
    std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max();
    bool aborted = false;
    bool time_aborted = false;

    [[nodiscard]] bool should_stop() {
        if (aborted) {
            return true;
        }
        if (node_budget > 0 && nodes >= node_budget) {
            aborted = true;
            return true;
        }
        if ((nodes & kCheckMask) != 0) {
            return false;
        }
        check_cancelled(cancelled);
        if (deadline != std::chrono::steady_clock::time_point::max() &&
            std::chrono::steady_clock::now() >= deadline) {
            aborted = true;
            time_aborted = true;
            return true;
        }
        return false;
    }
};

// 独立决策只复用分配好的空间。逻辑清空后，读档和固定节点预算的结果不受上一手影响。
TranspositionTable& fresh_table() {
    thread_local TranspositionTable table;
    table.clear();
    return table;
}

// 竞速评估随每条分支更新下标，n-tuple 评估仍直接读棋盘。
class LeafEvaluator {
public:
    LeafEvaluator(const core::Board& board, const NtupleWeights* ntuple) : ntuple_(ntuple) {
        if (ntuple_ == nullptr) {
            race_.emplace(board);
        }
    }

    [[nodiscard]] bool uses_race() const {
        return race_.has_value();
    }

    [[nodiscard]] LeafEvaluator after(const core::Board& board, const core::Move& move) const {
        auto next = *this;
        if (race_) {
            next.race_ = race_->after(board, move);
        }
        return next;
    }

    [[nodiscard]] double value(const core::GameState& state, core::Side root) const {
        return race_ ? race_->win_rate(state, root) : ntuple_->value(state, root);
    }

private:
    const NtupleWeights* ntuple_;
    std::optional<RaceCodes> race_;
};

double terminal_value(core::Side winner, core::Side root, int depth) {
    if (winner == core::Side::None) {
        return 0.0;
    }
    // 加/减 depth 让"更早获胜"优于"更晚获胜"，"更晚失败"优于"更早失败"。
    if (winner == root) {
        return 1.0 + kTerminalDepthBonus * static_cast<double>(depth);
    }
    return -kTerminalDepthBonus * static_cast<double>(depth);
}

SearchValue chance_node_impl(const core::GameState& state, int depth, core::Side root,
                             const LeafEvaluator& eval, const PiecePositions& positions,
                             SearchContext& ctx, endgame::Probe probe);

SearchValue search_after_move(const core::GameState& state, const core::Move& move, int depth,
                              core::Side root, const LeafEvaluator& eval,
                              const PiecePositions& positions, SearchContext& ctx,
                              endgame::Probe probe) {
    const auto child = core::detail::apply_legal_move_and_settle(state, move);
    if (child.winner != core::Side::None) {
        return {terminal_value(child.winner, root, depth), true};
    }
    // 最后一层只估分或查残局表，不再找棋子或读写置换表。
    return chance_node_impl(child, depth - 1, root, eval.after(state.board, move),
                            depth > 1 ? positions.after(state.board, move) : positions, ctx,
                            probe.after(state.board, move));
}

double move_node_impl(const core::GameState& state, int depth, core::Side root,
                      const LeafEvaluator& eval, const PiecePositions& positions,
                      SearchContext& ctx, endgame::Probe probe) {
    ++ctx.nodes;
    if (ctx.should_stop()) {
        return 0.0;
    }
    if (depth <= 0) {
        return eval.value(state, root);
    }
    if (state.winner != core::Side::None) {
        return terminal_value(state.winner, root, depth);
    }

    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(state.rules_view());
    if (moves.empty()) {
        // 正常对局不会出现；搜索到异常局面时退化为静态评估，而不是抛异常中断整次搜索。
        return eval.value(state, root);
    }

    const bool maximizing = (state.current_side == root);
    double best = maximizing ? -std::numeric_limits<double>::infinity()
                             : std::numeric_limits<double>::infinity();
    for (const core::Move& move : moves) {
        const auto value = search_after_move(state, move, depth, root, eval, positions, ctx, probe);
        if (ctx.aborted) {
            return 0.0;
        }
        best = maximizing ? std::max(best, value.score) : std::min(best, value.score);
    }
    return best;
}

SearchValue chance_node_impl(const core::GameState& state, int depth, core::Side root,
                             const LeafEvaluator& eval, const PiecePositions& positions,
                             SearchContext& ctx, endgame::Probe probe) {
    // 节点预算只统计实际进入搜索的节点，复用同一个竞速评分时不重复计数。
    ++ctx.nodes;
    ++ctx.chance_nodes;
    if (ctx.should_stop()) {
        return {};
    }
    // 骰点尚未揭晓，表中已包含六种结果的平均值。最后一层也优先用精确胜率。
    if (probe.covered()) {
        return {endgame::table().win_rate(state, root), true};
    }
    if (depth <= 0) {
        return {eval.value(state, root), false};
    }
    if (state.winner != core::Side::None) {
        return {terminal_value(state.winner, root, depth), true};
    }

    std::optional<TranspositionTable::Key> key;
    if (ctx.table != nullptr) {
        key.emplace(positions, state.current_side, depth);
        SearchValue cached;
        if (ctx.table->lookup(*key, cached)) {
            return cached;
        }
    }

    // 行棋方看到骰点后再选子。不同点数若允许同一着法，走完后的局面相同。
    // 因此先为每枚可动棋子搜索一次最优走法，再按各骰点的可选编号取最优值。
    const core::Side mover = state.current_side;
    const bool maximizing = (mover == root);
    constexpr double kInfinity = std::numeric_limits<double>::infinity();

    std::array<std::optional<double>, core::Board::kPiecesPerSide + 1> piece_value{};
    bool solved = true;
    core::GameState with_dice = state;
    with_dice.phase = core::Phase::Thinking;
    const auto search = [&](const core::Move& move) {
        return search_after_move(with_dice, move, depth, root, eval, positions, ctx, probe);
    };

    // 竞速表只看各编号到目标角的距离。走到空格且距离不变时，不同棋子也能共用评分。
    std::optional<SearchValue> unchanged;
    for (int id = 1; id <= core::Board::kPiecesPerSide; ++id) {
        const auto from = positions.find(mover, id);
        if (!from) {
            continue;
        }
        // 每枚存活棋子都有对应的骰面，掷中该编号时只能走它。
        with_dice.current_dice = id;
        const auto moves = core::rules::collect_moves_from(mover, *from);
        // 走近一步只会改变当前棋子的距离，因此每枚棋子单独保存这份评分。
        std::optional<SearchValue> closer;
        const auto score_move = [&](const core::Move& move) {
            if (depth != 1 || !eval.uses_race() ||
                state.board.at(move.to).side != core::Side::None) {
                return search(move);
            }
            const int distance = distance_to_goal(move.to, mover);
            if (distance == 0) {
                return search(move);  // 进角按终局计分
            }
            auto& leaf = distance == distance_to_goal(move.from, mover) ? unchanged : closer;
            if (!leaf) {
                leaf = search(move);
            }
            return *leaf;
        };

        double best = maximizing ? -kInfinity : kInfinity;
        for (const core::Move& move : moves) {
            const auto value = score_move(move);
            if (ctx.aborted) {
                return {};
            }
            // 暂时落后的走法也可能在下一轮反超，复用的估分同样表示还没算到底。
            solved = solved && value.solved;
            best = maximizing ? std::max(best, value.score) : std::min(best, value.score);
        }
        piece_value[static_cast<std::size_t>(id)] = best;
    }

    // 每枚在场棋子都有评分，选子时无需为每个骰点重新扫描棋盘。
    const auto alive = [&](int id) {
        return piece_value[static_cast<std::size_t>(id)].has_value();
    };
    double sum = 0.0;
    for (int dice = 1; dice <= core::kDiceFaceCount; ++dice) {
        double face = maximizing ? -kInfinity : kInfinity;
        for (int id : core::rules::selectable_ids_for(dice, alive)) {
            if (id <= 0) {
                continue;
            }
            const double value = *piece_value[static_cast<std::size_t>(id)];
            face = maximizing ? std::max(face, value) : std::min(face, value);
        }
        // 和走子节点一样，只有在该骰面无棋可走时才做静态评估。
        if (face == kInfinity || face == -kInfinity) {
            solved = false;
            face = eval.value(state, root);
        }
        sum += face;
    }
    const SearchValue value{sum / static_cast<double>(core::kDiceFaceCount), solved};
    if (key) {
        ctx.table->store(*key, value);
    }
    return value;
}

}  // namespace

double search_move_node(const core::GameState& state, int depth, core::Side root,
                        const NtupleWeights* ntuple, TranspositionTable* tt, endgame::Probe probe,
                        const std::atomic_bool* cancelled) {
    SearchContext ctx;
    ctx.table = tt;
    ctx.cancelled = cancelled;
    return move_node_impl(state, depth, root, LeafEvaluator(state.board, ntuple),
                          PiecePositions(state.board), ctx, probe);
}

double search_chance_node(const core::GameState& state, int depth, core::Side root,
                          const NtupleWeights* ntuple, TranspositionTable* tt,
                          endgame::Probe probe) {
    SearchContext ctx;
    ctx.table = tt;
    return chance_node_impl(state, depth, root, LeafEvaluator(state.board, ntuple),
                            PiecePositions(state.board), ctx, probe)
        .score;
}

SearchOutcome choose_expectiminimax(const core::GameState& state,
                                    const ExpectiminimaxConfig& options,
                                    const NtupleWeights* ntuple, endgame::Probe probe,
                                    TranspositionTable* cache, const std::atomic_bool* cancelled) {
    check_cancelled(cancelled);
    if (!options.valid_depth()) {
        throw std::invalid_argument("搜索深度与预算不匹配");
    }
    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(state.rules_view());
    if (moves.empty()) {
        throw std::invalid_argument("局面没有合法着法可走");
    }

    SearchOutcome outcome;
    outcome.move = moves[0];
    // Botzone 的 player1_side 固定为红方，评分视角必须取本手实际行棋方。
    const core::Side root = state.current_side;
    if (cache != nullptr) {
        if (ntuple != nullptr) {
            // 权重文件可能已被重新加载，不能凭文件名判断两次估分是否相同。
            cache->clear();
        } else {
            cache->begin_turn(root, probe.enabled());
        }
    }
    if (moves.size() == 1) {
        // 唯一着法无需搜索：不消耗预算，也不改变对外语义。
        return outcome;
    }

    const LeafEvaluator eval(state.board, ntuple);
    const PiecePositions positions(state.board);
    const int first_depth = options.has_budget() ? options.min_depth : options.max_depth;

    SearchContext ctx;
    ctx.table = cache != nullptr ? cache : &fresh_table();
    ctx.cancelled = cancelled;
    ctx.node_budget = options.node_budget;
    if (options.time_budget_ms > 0) {
        ctx.deadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(options.time_budget_ms);
    }

    std::vector<ScoredMove> scores;
    scores.reserve(moves.size());
    // 每走一步，所有棋子到目标角的横纵距离之和至少减少一格。即使不设上限也能算到底。
    for (int depth = first_depth; options.max_depth == 0 || depth <= options.max_depth; ++depth) {
        scores.clear();
        bool solved = true;
        const auto search = [&](const core::Move& move) {
            const auto value =
                search_after_move(state, move, depth, root, eval, positions, ctx, probe);
            if (!ctx.aborted) {
                solved = solved && value.solved;
                scores.push_back({move, value.score});
            }
        };

        // 加深中断时会走上一轮选中的棋。先搜它，让下一手有机会复用已算完的子树。
        search(outcome.move);
        for (const core::Move& move : moves) {
            if (ctx.aborted) {
                break;
            }
            if (move != outcome.move) {
                search(move);
            }
        }

        if (ctx.aborted) {
            // 保留上一轮完整结果。首轮就中断时，尚未搜索的走法中也可能有一步胜着。
            if (outcome.stats.depth_reached == 0) {
                if (const auto win = direct_move(state, moves)) {
                    outcome.move = *win;
                } else if (!scores.empty()) {
                    outcome.move = pick_best_move(state, scores);
                }
            }
            break;
        }

        outcome.move = pick_best_move(state, scores);
        outcome.stats.depth_reached = depth;
        outcome.stats.solved = solved;
        if (solved) {
            break;
        }
    }

    outcome.stats.nodes = ctx.nodes;
    outcome.stats.chance_nodes = ctx.chance_nodes;
    outcome.stats.tt_full_skips = ctx.table->full_skips();
    outcome.stats.time_aborted = ctx.time_aborted;
    return outcome;
}

core::Move choose_expectiminimax(const core::GameState& state, int max_depth,
                                 const NtupleWeights* ntuple) {
    ExpectiminimaxConfig options;
    options.min_depth = std::max(1, max_depth);
    options.max_depth = std::max(1, max_depth);
    return choose_expectiminimax(state, options, ntuple).move;
}

}  // namespace ai::detail
