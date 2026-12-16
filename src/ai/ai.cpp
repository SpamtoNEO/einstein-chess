/// @file src/ai/ai.cpp
/// @brief 决策分发、随机档、随机源与布阵。
///
/// 搜索和评估由各自的模块实现。这里统一校验阶段、按档位分发，并提供可复现的选步辅助函数。

#include "ai.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "ai_internal.h"
#include "baseline.h"
#include "core/board.h"
#include "core/game_detail.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "core/validation.h"
#include "expectiminimax.h"
#include "fnv1a.h"
#include "graph.h"
#include "mcts.h"
#include "ntuple.h"
#include "race_eval.h"

namespace ai {

namespace {

// 全局只保存种子，抽签引擎在每次决策时按“种子 + 局面”现构造：同一局面在同一种子下
// 必须给出同一决策，否则读档后的续玩会和存档前分叉，而存档里并没有 AI 的内部状态。
// 用原子量保存种子，保证 `set_random_seed()` 与并发的只读决策之间没有数据竞争。
std::atomic<std::uint32_t> g_seed{std::random_device{}()};

// 标准 FNV-1a 64；编码顺序固定为“行棋方、阶段、骰点、每方格子的方与编号”。
// 没有骰点时写 0；骰点 1~6 直接写值，避免依赖 optional 的内存表示。
std::uint64_t hash_state(const core::GameState& state) {
    detail::Fnv1a64 hasher;
    hasher.update(static_cast<std::uint8_t>(state.current_side));
    hasher.update(static_cast<std::uint8_t>(state.phase_code()));
    hasher.update(static_cast<std::uint8_t>(state.current_dice.value_or(0)));
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const core::Piece& piece = state.board.at({x, y});
            hasher.update(static_cast<std::uint8_t>(piece.side));
            hasher.update(static_cast<std::uint8_t>(piece.id));
        }
    }
    return hasher.value();
}

}  // namespace

namespace detail {

// 每个决策点一个独立引擎：输入只由种子与局面决定，因此决策与调用次数、调用顺序无关。
std::mt19937 make_engine(const core::GameState& state) {
    const std::uint64_t mixed = hash_state(state) ^ g_seed.load(std::memory_order_relaxed);
    return std::mt19937(static_cast<std::uint32_t>(mixed ^ (mixed >> 32)));
}

std::optional<core::Move> direct_move(const core::GameState& state,
                                      const core::rules::LegalMoveList& moves) {
    if (moves.empty()) {
        throw std::invalid_argument("局面没有合法着法可走");
    }
    if (moves.size() == 1) {
        return moves[0];
    }

    // 边界估值也可能达到 1，先取已经能进角或吃光对方的走法。
    for (const core::Move& move : moves) {
        if (core::detail::apply_legal_move_and_settle(state, move).winner == state.current_side) {
            return move;
        }
    }
    return std::nullopt;
}

core::Move pick_tied_move(const core::GameState& state, const std::vector<core::Move>& moves,
                          core::Side root) {
    // 调用方保证 scores 里至少有一个最优着法；空表时返回默认着法而不是对 size()-1
    // 取模（那是未定义行为）。
    if (moves.empty()) {
        return core::Move{};
    }
    int best_distance = std::numeric_limits<int>::max();
    for (const core::Move& move : moves) {
        best_distance = std::min(best_distance, distance_to_goal(move.to, root));
    }

    std::vector<core::Move> closest;
    for (const core::Move& move : moves) {
        if (distance_to_goal(move.to, root) == best_distance) {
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

}  // namespace detail

namespace {

// 大小写不敏感地比较 ASCII 标记；调用方先保证长度相同。
bool token_equals(std::string_view lhs, std::string_view rhs) {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(lhs[i])) !=
            std::tolower(static_cast<unsigned char>(rhs[i]))) {
            return false;
        }
    }
    return true;
}

// 所有档位共用的前置检查：走子只在“某一方思考中”的阶段有语义，放在分发之前，
// 保证切换档位不改变调用方看到的错误行为。
void require_thinking_phase(const core::GameState& state) {
    if (state.phase != core::Phase::Thinking) {
        throw std::invalid_argument("现在还不能移动");
    }
}

// 把配置里的深度与预算原样交给搜索；两种模式由预算字段是否为零决定。
detail::SearchOptions to_search_options(const SearchConfig& config) {
    detail::SearchOptions options;
    options.min_depth = config.min_depth;
    options.max_depth = config.max_depth;
    options.node_budget = config.node_budget;
    options.time_budget_ms = config.time_budget_ms;
    return options;
}

}  // namespace

std::string level_name(Level level) {
    for (const LevelPreset& preset : kLevelPresets) {
        if (preset.level == level) {
            return std::string(preset.name);
        }
    }
    // 兜住通过 static_cast 传入的越界值，避免界面显示空串。
    return "未知";
}

std::string_view level_token(Level level) {
    for (const LevelPreset& preset : kLevelPresets) {
        if (preset.level == level) {
            return preset.token;
        }
    }
    return {};
}

std::optional<Level> parse_level_token(std::string_view token) {
    if (token.empty()) {
        return std::nullopt;
    }
    for (const LevelPreset& preset : kLevelPresets) {
        if (token_equals(token, preset.token)) {
            return preset.level;
        }
    }
    return std::nullopt;
}

std::string_view search_token(SearchKind search) {
    switch (search) {
        case SearchKind::Random:
            return "random";
        case SearchKind::Expectiminimax:
            return "search";
        case SearchKind::Mcts:
            return "mcts";
        case SearchKind::Graph:
            return "graph";
        case SearchKind::Greedy:
            return "greedy";
        case SearchKind::Defense:
            return "defense";
        default:
            return {};
    }
}

std::string_view eval_token(EvalKind eval) {
    switch (eval) {
        case EvalKind::Race:
            return "race";
        case EvalKind::Ntuple:
            return "ntuple";
        default:
            return {};
    }
}

std::optional<SearchKind> parse_search_token(std::string_view token) {
    if (token.empty()) {
        return std::nullopt;
    }
    if (token_equals(token, search_token(SearchKind::Random))) {
        return SearchKind::Random;
    }
    if (token_equals(token, search_token(SearchKind::Expectiminimax))) {
        return SearchKind::Expectiminimax;
    }
    if (token_equals(token, search_token(SearchKind::Mcts))) {
        return SearchKind::Mcts;
    }
    if (token_equals(token, search_token(SearchKind::Graph))) {
        return SearchKind::Graph;
    }
    if (token_equals(token, search_token(SearchKind::Greedy))) {
        return SearchKind::Greedy;
    }
    if (token_equals(token, search_token(SearchKind::Defense))) {
        return SearchKind::Defense;
    }
    return std::nullopt;
}

std::optional<EvalKind> parse_eval_token(std::string_view token) {
    if (token.empty()) {
        return std::nullopt;
    }
    if (token_equals(token, eval_token(EvalKind::Race))) {
        return EvalKind::Race;
    }
    if (token_equals(token, eval_token(EvalKind::Ntuple))) {
        return EvalKind::Ntuple;
    }
    return std::nullopt;
}

std::string player_name(const PlayerConfig& config) {
    std::string name;
    switch (config.search) {
        case SearchKind::Random:
            name = "随机";
            break;
        case SearchKind::Expectiminimax:
            name = "期望搜索";
            break;
        case SearchKind::Mcts:
            name = "蒙特卡洛树搜索";
            break;
        case SearchKind::Graph:
            name = "有界图搜索";
            break;
        case SearchKind::Greedy:
            name = "贪婪（一层）";
            break;
        case SearchKind::Defense:
            name = "防守（一层）";
            break;
        default:
            name = "未知";
            break;
    }
    if (config.eval == EvalKind::Ntuple) {
        name += " + n-tuple";
    }
    return name;
}

const PlayerConfig* level_preset(Level level) noexcept {
    for (const LevelPreset& preset : kLevelPresets) {
        if (preset.level == level) {
            return &preset.config;
        }
    }
    return nullptr;
}

double estimate_win_rate(const core::GameState& state) {
    // 对外接口固定按"当前行棋方"解释；search 内部则显式传根方。
    if (state.current_side == core::Side::None) {
        return 0.0;
    }
    return detail::win_rate(state, state.current_side);
}

void set_random_seed(unsigned int seed) {
    g_seed.store(static_cast<std::uint32_t>(seed), std::memory_order_relaxed);
}

core::Board::Layout decide_layout() {
    return kDefaultLayout;
}

core::Move decide_move(const core::GameState& state, const PlayerConfig& config) {
    require_thinking_phase(state);
    // 入口校验局面：搜索内部对"棋子位置与骰面是否自洽"是暗含假设的，外部传进来的
    // 坏局面会让搜索给出穿越棋盘的着法，而不是在调用边界报错。
    core::require_valid_state(state);
    if (!is_valid_player_config(config)) {
        throw std::invalid_argument("不支持的 AI 搜索/评估组合");
    }

    switch (config.search) {
        case SearchKind::Random:
            return detail::choose_random_move(state);
        case SearchKind::Greedy:
            return detail::choose_greedy_move(state);
        case SearchKind::Defense:
            return detail::choose_defense_move(state);
        case SearchKind::Expectiminimax:
            if (config.eval == EvalKind::Race) {
                return detail::choose_expectiminimax(
                           state, to_search_options(config.expectiminimax), nullptr)
                    .move;
            } else {
                const std::string path = config.weights_path.empty()
                                             ? detail::default_ntuple_weights_path()
                                             : std::string(config.weights_path);
                const detail::NtupleWeights& weights = detail::cached_ntuple_weights(path);
                return detail::choose_expectiminimax(
                           state, to_search_options(config.expectiminimax), &weights)
                    .move;
            }
        case SearchKind::Mcts:
            if (config.eval == EvalKind::Race) {
                return detail::choose_mcts(state, config.mcts);
            } else {
                const std::string path = config.weights_path.empty()
                                             ? detail::default_ntuple_weights_path()
                                             : std::string(config.weights_path);
                const detail::NtupleWeights& weights = detail::cached_ntuple_weights(path);
                return detail::choose_mcts(state, config.mcts, &weights);
            }
        case SearchKind::Graph:
            if (config.eval == EvalKind::Race) {
                return detail::choose_graph(state, config.graph);
            } else {
                const std::string path = config.weights_path.empty()
                                             ? detail::default_ntuple_weights_path()
                                             : std::string(config.weights_path);
                const detail::NtupleWeights& weights = detail::cached_ntuple_weights(path);
                return detail::choose_graph(state, config.graph, &weights);
            }
        default:
            throw std::invalid_argument("未知的 AI 搜索算法");
    }
}

core::Move decide_move(const core::GameState& state, Level level) {
    const PlayerConfig* config = level_preset(level);
    if (config == nullptr) {
        // 枚举值由调用方 static_cast 伪造时显式报错，而不是静默降级到某个档位。
        throw std::invalid_argument("未知的 AI 档位");
    }
    return decide_move(state, *config);
}

}  // namespace ai
