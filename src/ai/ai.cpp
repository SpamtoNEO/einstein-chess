/// @file src/ai/ai.cpp
/// @brief 决策分发、随机档、随机源与布阵。
///
/// 具体搜索与评估由 `expectiminimax`、`mcts`、`race_eval` 提供；本文件只负责档位分发、
/// “种子 + 局面”的复现约定，以及所有档位共用的阶段校验。

#include "ai.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "ai_internal.h"
#include "core/board.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "expectiminimax.h"
#include "mcts.h"
#include "ntuple.h"
#include "race_eval.h"

namespace ai {

namespace {

// 全局只保存种子，抽签引擎在每次决策时按“种子 + 局面”现构造：同一局面在同一种子下
// 必须给出同一决策，否则读档后的续玩会和存档前分叉，而存档里并没有 AI 的内部状态。
// 用原子量保存种子，保证 `set_random_seed()` 与并发的只读决策之间没有数据竞争。
std::atomic<std::uint32_t> g_seed{std::random_device{}()};

// FNV-1a：把决定走法的局面字段混成一个 64 位值，作为引擎种子的一部分。
std::uint64_t hash_state(const core::GameState& state) {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::uint64_t value) {
        hash ^= value;
        hash *= 1099511628211ULL;
    };
    mix(static_cast<std::uint64_t>(state.current_side));
    mix(static_cast<std::uint64_t>(state.phase));
    mix(static_cast<std::uint64_t>(state.current_dice.value_or(-1)));
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const core::Piece& piece = state.board.at({x, y});
            mix(static_cast<std::uint64_t>(piece.side));
            mix(static_cast<std::uint64_t>(piece.id));
        }
    }
    return hash;
}

}  // namespace

namespace detail {

// 每个决策点一个独立引擎：输入只由种子与局面决定，因此决策与调用次数、调用顺序无关。
std::mt19937 make_engine(const core::GameState& state) {
    const std::uint64_t mixed = hash_state(state) ^ g_seed.load(std::memory_order_relaxed);
    return std::mt19937(static_cast<std::uint32_t>(mixed ^ (mixed >> 32)));
}

}  // namespace detail

namespace {

// 所有档位共用的前置检查：走子只在“某一方思考中”的阶段有语义，放在分发之前，
// 保证切换档位不改变调用方看到的错误行为。
void require_thinking_phase(const core::GameState& state) {
    if (state.phase != core::Phase::Player1Thinking &&
        state.phase != core::Phase::Player2Thinking) {
        throw std::invalid_argument("现在还不能移动");
    }
}

// 随机档的走子策略：在全部合法着法中均匀随机挑一步，不考虑吃子、位置或胜负。
// 合法着法枚举交给 core::rules，AI 不复制规则，换实现也不会产生非法着法。
core::Move choose_random_move(const core::GameState& state) {
    const std::vector<core::Move> moves = core::rules::generate_legal_moves(state);
    if (moves.empty()) {
        throw std::invalid_argument("局面没有合法着法可走");
    }
    std::mt19937 gen = detail::make_engine(state);
    std::uniform_int_distribution<std::size_t> dist(0, moves.size() - 1);
    return moves[dist(gen)];
}

}  // namespace

std::string level_name(Level level) {
    for (const LevelInfo& info : kLevelInfos) {
        if (info.level == level) {
            return std::string(info.name);
        }
    }
    // 兜住通过 static_cast 传入的越界值，避免界面显示空串。
    return "未知";
}

std::string_view level_token(Level level) {
    for (const LevelInfo& info : kLevelInfos) {
        if (info.level == level) {
            return info.token;
        }
    }
    return {};
}

std::optional<Level> parse_level_token(std::string_view token) {
    if (token.empty()) {
        return std::nullopt;
    }
    for (const LevelInfo& info : kLevelInfos) {
        if (token.size() != info.token.size()) {
            continue;
        }
        bool matches = true;
        for (std::size_t i = 0; i < token.size(); ++i) {
            const int folded = std::tolower(static_cast<unsigned char>(token[i]));
            if (folded != static_cast<unsigned char>(info.token[i])) {
                matches = false;
                break;
            }
        }
        if (matches) {
            return info.level;
        }
    }
    return std::nullopt;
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

std::array<int, core::Board::kChessCount> decide_layout() {
    // 先构造顺序排列再打乱，结果天然是 1~6 的合法排列，无需额外校验。
    std::array<int, core::Board::kChessCount> layout{1, 2, 3, 4, 5, 6};
    std::mt19937 gen(g_seed.load(std::memory_order_relaxed));
    std::shuffle(layout.begin(), layout.end(), gen);
    return layout;
}

core::Move decide_move(const core::GameState& state, Level level) {
    // 先统一校验阶段：各档位对“现在能不能走”的判定必须完全一致。
    require_thinking_phase(state);

    switch (level) {
        case Level::Random:
            return choose_random_move(state);
        case Level::Search:
            return detail::choose_expectiminimax(state, SearchConfig{}.max_depth);
        case Level::Mcts:
            return detail::choose_mcts(state, MctsConfig{});
        case Level::MctsNtuple: {
            // 每次决策重新读取，避免进程级缓存与“种子 + 局面”复现契约、热更新权重冲突；
            // 约 0.9 MB 的文件在桌面环境是毫秒级开销。
            const detail::NtupleWeights weights =
                detail::NtupleWeights::load(detail::default_ntuple_weights_path());
            return detail::choose_mcts(state, MctsConfig{}, &weights);
        }
        default:
            // 枚举值由调用方 static_cast 伪造时显式报错，而不是静默降级到某个档位。
            throw std::invalid_argument("未知的 AI 档位");
    }
}

core::Move decide_move(const core::GameState& state, const SearchConfig& config) {
    require_thinking_phase(state);
    return detail::choose_expectiminimax(state, config.max_depth);
}

core::Move decide_move(const core::GameState& state, const SearchNtupleConfig& config) {
    require_thinking_phase(state);
    const std::string path =
        config.weights_path.empty() ? detail::default_ntuple_weights_path() : config.weights_path;
    const detail::NtupleWeights weights = detail::NtupleWeights::load(path);
    return detail::choose_expectiminimax(state, config.search.max_depth, &weights);
}

core::Move decide_move(const core::GameState& state, const MctsConfig& config) {
    require_thinking_phase(state);
    return detail::choose_mcts(state, config);
}

core::Move decide_move(const core::GameState& state, const NtupleConfig& config) {
    require_thinking_phase(state);
    const std::string path =
        config.weights_path.empty() ? detail::default_ntuple_weights_path() : config.weights_path;
    const detail::NtupleWeights weights = detail::NtupleWeights::load(path);
    return detail::choose_mcts(state, config.mcts, &weights);
}

}  // namespace ai
