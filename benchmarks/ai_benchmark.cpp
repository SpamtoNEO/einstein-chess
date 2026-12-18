/// @file benchmarks/ai_benchmark.cpp
/// @brief 测量四种固定局面的单步搜索延迟。对局胜率由 einstein_match 测量。

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <exception>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ai/ai.h"
#include "ai/expectiminimax.h"
#include "core/game_state.h"
#include "core/types.h"
#include "core/validation.h"
#include "parse/args.h"
#include "parse/integer.h"

namespace {

// 单步基准独立指定深度，避免界面档位调整改变测量条件。
constexpr int kSearchDepth = 4;
// 最近秩法下，20 个样本的 p95 只取到次大值。观察尾部延迟需增加样本。
constexpr int kLatencyRepeats = 20;

constexpr int kMinRepeats = 5;
constexpr int kMaxDepth = 10;

void put_piece(core::GameState& state, std::size_t x, std::size_t y, core::Side side, int id) {
    state.board.at({x, y}) = core::Piece{side, id};
}

core::GameState make_opening_state() {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::Red;
    state.phase = core::Phase::Thinking;
    state.current_dice = 5;
    state.player1_ready = true;
    state.player2_ready = true;

    const core::Board::Layout layout{1, 2, 3, 4, 5, 6};
    state.board.setup_custom(core::Side::Red, layout);
    state.board.setup_custom(core::Side::Blue, layout);
    return state;
}

// 红 5 缺席，掷出 5 后可选红 4 或红 6，二者各有三个方向。
core::GameState make_fallback_state() {
    auto state = make_opening_state();
    state.board.at({1, 1}) = core::Piece{core::Side::None, 0};
    state.board.at({3, 3}) = core::Piece{core::Side::None, 0};
    return state;
}

// 红 3 可以斜走吃蓝 2，也可以保留双方棋子。
core::GameState make_midgame_state() {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::Red;
    state.phase = core::Phase::Thinking;
    state.current_dice = 3;
    state.player1_ready = true;
    state.player2_ready = true;

    put_piece(state, 0, 0, core::Side::Red, 1);
    put_piece(state, 1, 1, core::Side::Red, 2);
    put_piece(state, 2, 2, core::Side::Red, 3);
    put_piece(state, 3, 0, core::Side::Red, 4);
    put_piece(state, 4, 4, core::Side::Blue, 1);
    put_piece(state, 3, 3, core::Side::Blue, 2);
    put_piece(state, 2, 4, core::Side::Blue, 3);
    put_piece(state, 1, 4, core::Side::Blue, 4);
    return state;
}

core::GameState make_endgame_state() {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::Red;
    state.phase = core::Phase::Thinking;
    state.current_dice = 2;
    state.player1_ready = true;
    state.player2_ready = true;

    put_piece(state, 2, 1, core::Side::Red, 1);
    put_piece(state, 3, 3, core::Side::Red, 2);
    put_piece(state, 2, 4, core::Side::Blue, 1);
    put_piece(state, 1, 2, core::Side::Blue, 2);
    return state;
}

// 按最近秩法取分位数，输入须已升序排列。
double percentile(const std::vector<double>& sorted, double fraction) {
    if (sorted.empty()) {
        return 0.0;
    }
    const auto rank =
        static_cast<std::size_t>(std::ceil(fraction * static_cast<double>(sorted.size())));
    const std::size_t index = std::min(rank == 0 ? 0 : rank - 1, sorted.size() - 1);
    return sorted[index];
}

struct Options {
    ai::ExpectiminimaxConfig search{kSearchDepth};
    int repeats = kLatencyRepeats;  ///< 每个局面的重复次数
    bool help = false;              ///< 显示帮助
};

[[nodiscard]] bool parse_int(std::string_view text, int& value) {
    const auto values = parse::integers<1>(text);
    if (!values) {
        return false;
    }
    value = (*values)[0];
    return true;
}

void print_usage(std::ostream& out) {
    out << "用法: einstein_benchmark [选项]\n"
        << "\n"
        << "  --depth <0-" << kMaxDepth << ">     最大搜索深度（默认 " << kSearchDepth
        << "，有预算时 0 表示不限深度）\n"
        << "  --min-depth <1-" << kMaxDepth
        << ">  迭代加深的起始深度（默认 1；仅当预算 >0 时生效）\n"
        << "  --node-budget <整数>  一次决策的节点预算，最多 " << ai::kMaxNodeBudget
        << "，0 表示不限（默认 0）\n"
        << "  --time-budget <毫秒>  一次决策的墙钟预算，最多 " << ai::kMaxTimeBudgetMs
        << "，0 表示不设时限（默认 0）\n"
        << "  --repeats <整数>      每个局面的重复次数，至少 " << kMinRepeats << "（默认 "
        << kLatencyRepeats << "）\n"
        << "  --help                显示本说明\n"
        << "\n"
        << "输出四个局面的单步延迟；时间只在同一台机器、同样并行度下可比。\n";
}

constexpr std::array<parse::OptionSpec, 6> kOptionSpecs{{
    {"--help", false, ""},
    {"--depth", true, "<n>"},
    {"--repeats", true, "<n>"},
    {"--min-depth", true, "<n>"},
    {"--node-budget", true, "<n>"},
    {"--time-budget", true, "<ms>"},
}};

[[nodiscard]] std::optional<Options> parse_options(int argc, char** argv, std::string& error) {
    Options options;
    parse::Args args(argc, argv, kOptionSpecs);
    parse::Args::Option option;
    while (true) {
        const parse::Args::Status status = args.next(option);
        if (status == parse::Args::Status::Done) {
            break;
        }
        if (status == parse::Args::Status::Positional) {
            error = "多余的参数: " + std::string(option.value);
            return std::nullopt;
        }
        if (status == parse::Args::Status::Unknown) {
            error = "未知参数: " + std::string(option.name) + "（可用: " + args.usage() + "）";
            return std::nullopt;
        }
        if (status == parse::Args::Status::MissingValue) {
            error = std::string(option.name) + " 缺少值";
            return std::nullopt;
        }
        if (status == parse::Args::Status::UnexpectedValue) {
            error = std::string(option.name) + " 不接受值";
            return std::nullopt;
        }

        const std::string_view name = option.name;
        const std::string_view value = option.value;
        if (name == "--help") {
            options.help = true;
            return options;
        }
        if (name == "--depth") {
            int depth = 0;
            if (!parse_int(value, depth) || depth < 0 || depth > kMaxDepth) {
                error = "--depth 必须在 0 到 " + std::to_string(kMaxDepth) + " 之间";
                return std::nullopt;
            }
            options.search.max_depth = depth;
            continue;
        }
        if (name == "--repeats") {
            int repeats = 0;
            if (!parse_int(value, repeats) || repeats < kMinRepeats) {
                error = "--repeats 不能小于 " + std::to_string(kMinRepeats);
                return std::nullopt;
            }
            options.repeats = repeats;
            continue;
        }
        if (name == "--min-depth") {
            int depth = 0;
            if (!parse_int(value, depth) || depth < 1 || depth > kMaxDepth) {
                error = "--min-depth 必须在 1 到 " + std::to_string(kMaxDepth) + " 之间";
                return std::nullopt;
            }
            options.search.min_depth = depth;
            continue;
        }
        if (name == "--node-budget") {
            int budget = 0;
            if (!parse_int(value, budget) || budget < 0 || budget > ai::kMaxNodeBudget) {
                error = "--node-budget 必须在 0 到 " + std::to_string(ai::kMaxNodeBudget) + " 之间";
                return std::nullopt;
            }
            options.search.node_budget = budget;
            continue;
        }
        if (name == "--time-budget") {
            int budget = 0;
            if (!parse_int(value, budget) || budget < 0 || budget > ai::kMaxTimeBudgetMs) {
                error =
                    "--time-budget 必须在 0 到 " + std::to_string(ai::kMaxTimeBudgetMs) + " 之间";
                return std::nullopt;
            }
            options.search.time_budget_ms = budget;
            continue;
        }
        error = "未知参数: " + std::string(name) + "（可用: " + args.usage() + "）";
        return std::nullopt;
    }
    if (!options.search.valid_depth()) {
        error = options.search.max_depth == 0 ? "--depth 0 必须设置节点或时间预算"
                                              : "--min-depth 不能超过 --depth";
        return std::nullopt;
    }
    return options;
}

void measure_latency(const core::GameState& state, std::string_view name,
                     const ai::PlayerConfig& config, int repeats) {
    // 先跑一次，排除首次分配/缓存冷启动对样本的干扰。
    [[maybe_unused]] const auto warmup = ai::decide_move(state, config);

    std::vector<double> samples;
    samples.reserve(static_cast<std::size_t>(repeats));
    for (int i = 0; i < repeats; ++i) {
        const auto start = std::chrono::steady_clock::now();
        [[maybe_unused]] const auto move = ai::decide_move(state, config);
        const auto end = std::chrono::steady_clock::now();
        const std::chrono::duration<double, std::milli> elapsed = end - start;
        samples.push_back(elapsed.count());
    }

    std::sort(samples.begin(), samples.end());

    // 额外跑一次取节点数与实际到达深度，只用于校准预算，不计入延迟样本。
    const auto probe = ai::detail::choose_expectiminimax(state, config.expectiminimax);

    std::cout << std::left << std::setw(10) << name << std::right << std::fixed
              << std::setprecision(2) << " min=" << std::setw(7) << samples.front()
              << " median=" << std::setw(7) << percentile(samples, 0.50) << " p95=" << std::setw(7)
              << percentile(samples, 0.95) << " max=" << std::setw(7) << samples.back()
              << " ms nodes=" << probe.stats.nodes << " depth=" << probe.stats.depth_reached
              << "\n";
}

}  // namespace

int main(int argc, char** argv) {
    std::string error;
    const auto parsed = parse_options(argc, argv, error);
    if (!parsed.has_value()) {
        std::cerr << "参数错误: " << error << "\n";
        print_usage(std::cerr);
        return 2;
    }
    if (parsed->help) {
        print_usage(std::cout);
        return 0;
    }

    try {
        const auto opening = make_opening_state();
        const auto fallback = make_fallback_state();
        const auto midgame = make_midgame_state();
        const auto endgame = make_endgame_state();
        core::require_valid_state(opening);
        core::require_valid_state(fallback);
        core::require_valid_state(midgame);
        core::require_valid_state(endgame);

        ai::PlayerConfig config;
        config.use_endgame_table = false;  // 基准测量期望搜索本身，包括残局用例。
        config.search = ai::SearchKind::Expectiminimax;
        config.expectiminimax = parsed->search;

        std::cout << "AI 基准: depth=" << parsed->search.max_depth
                  << ", min_depth=" << parsed->search.min_depth
                  << ", node_budget=" << parsed->search.node_budget
                  << ", time_budget_ms=" << parsed->search.time_budget_ms
                  << ", repeats=" << parsed->repeats << "\n";
        measure_latency(opening, "opening", config, parsed->repeats);
        measure_latency(fallback, "fallback", config, parsed->repeats);
        measure_latency(midgame, "midgame", config, parsed->repeats);
        measure_latency(endgame, "endgame", config, parsed->repeats);

        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "基准测试失败: " << exception.what() << "\n";
        return 1;
    }
}
