/// @file src/ai/expectiminimax.cpp
/// @brief Expectiminimax 搜索实现：固定深度，或按节点/墙钟预算的迭代加深。
///
/// 己方/对方是 MAX/MIN 节点，掷骰是 CHANCE 节点（1..kDiceFaceCount 等概率），叶节点用竞速
/// 胜率评估。搜索只读传入局面，CHANCE 节点只改自己的副本。
///
/// 迭代加深的预算按**节点数**而不是墙钟累计：同一局面在同一种子与同一预算下必定给出同一
/// 决策，所以搜索过程不读墙钟。墙钟预算只在调用方明确设成 >0 时生效（Botzone 适配层用它
/// 换取"上限内尽量深"），此时放弃复现承诺。

#include "expectiminimax.h"

#include <algorithm>
#include <chrono>
#include <limits>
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

// 墙钟预算的检查间隔：每 kTimeCheckMask + 1 个节点读一次时钟，最坏超调不到 1 ms。
constexpr long long kTimeCheckMask = 255;

/// @brief 一次决策内的节点计数与停机条件。
///
/// 计数与节点预算都不依赖墙钟，因此节点的展开顺序固定、中断点固定；`aborted` 一旦置位，
/// 上层必须丢弃本次迭代的结果，不能把半棵子树的值当成完整值使用。
///
/// 墙钟预算（`deadline`）只在调用方设置时才参与判断，触发时同样置 `aborted`，并额外记下
/// `time_aborted` 供调用方判断这次决策是否被截断。
struct SearchContext {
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
        if (deadline != std::chrono::steady_clock::time_point::max() &&
            (nodes & kTimeCheckMask) == 0 && std::chrono::steady_clock::now() >= deadline) {
            aborted = true;
            time_aborted = true;
            return true;
        }
        return false;
    }
};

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

double chance_node_impl(const core::GameState& state, int depth, core::Side root,
                        const NtupleWeights* ntuple, TranspositionTable* tt, SearchContext& ctx);

double move_node_impl(const core::GameState& state, int depth, core::Side root,
                      const NtupleWeights* ntuple, TranspositionTable* tt, SearchContext& ctx) {
    ++ctx.nodes;
    if (ctx.should_stop()) {
        return 0.0;
    }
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
            value = chance_node_impl(child, depth - 1, root, ntuple, tt, ctx);
        }
        if (ctx.aborted) {
            return 0.0;
        }
        if (maximizing) {
            best = std::max(best, value);
        } else {
            best = std::min(best, value);
        }
    }
    return best;
}

double chance_node_impl(const core::GameState& state, int depth, core::Side root,
                        const NtupleWeights* ntuple, TranspositionTable* tt, SearchContext& ctx) {
    // 机会节点另记一份：`nodes` 沿用"进入搜索的节点"口径（预算按它算，历史标定不必重算），
    // `chance_nodes` 单独计数，让"一步棋展开出多少机会节点"可以被观测。
    ++ctx.nodes;
    ++ctx.chance_nodes;
    if (ctx.should_stop()) {
        return 0.0;
    }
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
    //
    // 六个骰面共用同一批可动棋子：某枚棋子的某一步着法，在任何骰面下都通向同一个子局面，
    // 值也就相同。逐骰面展开会把这些子局面重复搜（开局约 1.8 倍、中局约 4.8 倍），
    // 所以先按棋子算一次最优值，再按骰面在这些值里取极值——结果与逐骰面展开逐位一致。
    const core::Side mover = state.current_side;
    const bool maximizing = (mover == root);
    const auto alive = [&](int id) { return state.board.has_piece(mover, id); };
    constexpr double kInfinity = std::numeric_limits<double>::infinity();

    std::array<bool, core::Board::kChessCount + 1> needed{};
    std::array<double, core::Board::kChessCount + 1> piece_value{};
    for (int dice = 1; dice <= core::kDiceFaceCount; ++dice) {
        for (int id : core::rules::selectable_ids_for(dice, alive)) {
            if (id > 0) {
                needed[static_cast<std::size_t>(id)] = true;
            }
        }
    }

    core::rules::RulesView view = state.rules_view();
    core::GameState with_dice = state;
    for (int id = 1; id <= core::Board::kChessCount; ++id) {
        if (!needed[static_cast<std::size_t>(id)]) {
            continue;
        }
        // 骰点设成该子编号时，可选集合恰好只含这枚棋子。
        view.dice = id;
        with_dice.current_dice = id;
        const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(view);
        double best = maximizing ? -kInfinity : kInfinity;
        for (const core::Move& move : moves) {
            const core::GameState child =
                core::detail::apply_legal_move_and_settle(with_dice, move);
            double value = 0.0;
            if (child.winner != core::Side::None) {
                value = terminal_value(child.winner, root, depth);
            } else {
                value = chance_node_impl(child, depth - 1, root, ntuple, tt, ctx);
            }
            if (ctx.aborted) {
                return 0.0;
            }
            best = maximizing ? std::max(best, value) : std::min(best, value);
        }
        piece_value[static_cast<std::size_t>(id)] = best;
    }

    // 某个骰面下一枚棋子都动不了时，逐骰面展开会退化为静态评估，这里保持同样口径。
    const double fallback = leaf_value(state, root, ntuple);
    double sum = 0.0;
    for (int dice = 1; dice <= core::kDiceFaceCount; ++dice) {
        double face = maximizing ? -kInfinity : kInfinity;
        for (int id : core::rules::selectable_ids_for(dice, alive)) {
            if (id <= 0) {
                continue;
            }
            const double value = piece_value[static_cast<std::size_t>(id)];
            face = maximizing ? std::max(face, value) : std::min(face, value);
        }
        sum += (face == kInfinity || face == -kInfinity) ? fallback : face;
        if (ctx.aborted) {
            return 0.0;
        }
    }
    const double value = sum / static_cast<double>(core::kDiceFaceCount);
    if (tt != nullptr) {
        tt->store(state, depth, value);
    }
    return value;
}

}  // namespace

double search_move_node(const core::GameState& state, int depth, core::Side root,
                        const NtupleWeights* ntuple, TranspositionTable* tt) {
    SearchContext ctx;
    return move_node_impl(state, depth, root, ntuple, tt, ctx);
}

double search_chance_node(const core::GameState& state, int depth, core::Side root,
                          const NtupleWeights* ntuple, TranspositionTable* tt) {
    SearchContext ctx;
    return chance_node_impl(state, depth, root, ntuple, tt, ctx);
}

SearchOutcome choose_expectiminimax(const core::GameState& state, const SearchOptions& options,
                                    const NtupleWeights* ntuple) {
    // 置换表是本次决策的局部缓存；不跨手复用，避免把上一局的深度/视角带进来。
    TranspositionTable table;

    const core::rules::LegalMoveList moves = core::rules::collect_legal_moves(state.rules_view());
    if (moves.empty()) {
        throw std::invalid_argument("局面没有合法着法可走");
    }

    SearchOutcome outcome;
    outcome.move = moves[0];
    if (moves.size() == 1) {
        // 唯一着法无需搜索：不消耗预算，也不改变对外语义。
        return outcome;
    }

    // 根节点行棋方必须取 current_side：Botzone 适配层会把 player1_side 固定为红方。
    const core::Side root = state.current_side;
    const int max_depth = std::max(1, options.max_depth);
    const bool limited = options.node_budget > 0 || options.time_budget_ms > 0;
    const int min_depth = limited ? std::clamp(options.min_depth, 1, max_depth) : max_depth;

    SearchContext ctx;
    ctx.node_budget = options.node_budget;
    if (options.time_budget_ms > 0) {
        ctx.deadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(options.time_budget_ms);
    }

    // 固定深度模式只跑一轮；迭代加深模式逐层加深，只有完整搜完的层才覆盖结果。
    for (int depth = min_depth; depth <= max_depth; ++depth) {
        double best = -std::numeric_limits<double>::infinity();
        std::vector<core::Move> best_moves;
        bool complete = true;

        for (const core::Move& move : moves) {
            const core::GameState child = core::detail::apply_legal_move_and_settle(state, move);
            double value = 0.0;
            if (child.winner != core::Side::None) {
                value = terminal_value(child.winner, root, depth);
            } else {
                value = chance_node_impl(child, depth - 1, root, ntuple, &table, ctx);
                if (ctx.aborted) {
                    complete = false;
                    break;
                }
            }

            if (best_moves.empty() || value > best + kMoveTieEpsilon) {
                best = value;
                best_moves.clear();
                best_moves.push_back(move);
            } else if (value > best - kMoveTieEpsilon) {
                best_moves.push_back(move);
            }
        }

        if (!complete) {
            // 本层没搜完：丢弃，回退到上一次完整的结果；若连起始层都没完成，
            // 用已算出的部分着法兜底（仍然确定：中断点由节点数决定）。
            if (!best_moves.empty() && outcome.stats.depth_reached == 0) {
                outcome.move = pick_tied_move(state, best_moves, root);
            }
            break;
        }

        // 竞速评估只返回胜率，必胜/必败时大量着法同分；统一按同一套同分偏好选一个。
        outcome.move = pick_tied_move(state, best_moves, root);
        outcome.stats.depth_reached = depth;
        if (!limited) {
            break;
        }
    }

    outcome.stats.nodes = ctx.nodes;
    outcome.stats.chance_nodes = ctx.chance_nodes;
    outcome.stats.tt_full_skips = table.full_skips();
    outcome.stats.time_aborted = ctx.time_aborted;
    return outcome;
}

core::Move choose_expectiminimax(const core::GameState& state, int max_depth,
                                 const NtupleWeights* ntuple) {
    SearchOptions options;
    options.min_depth = std::max(1, max_depth);
    options.max_depth = std::max(1, max_depth);
    return choose_expectiminimax(state, options, ntuple).move;
}

}  // namespace ai::detail
