/// @file benchmarks/ai_benchmark.cpp
/// @brief AI 单步延迟与对随机基线胜率的基准程序。
///
/// 输出两组数据：开局、降级选子、中局、残局四个局面的搜索延迟（中位数与 p95），
/// 以及期望搜索版对随机版 40 局的胜负。所有局面在计时前经 core::require_valid_state
/// 校验，计时结果只在同一台机器上横向比较。
///
/// 本目标不注册为 CTest 用例：正常构建会编译，CI 不运行，避免把机器噪声当成功能回归。

#include <algorithm>
#include <array>
#include <charconv>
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
#include "match_runner.h"
#include "parse/args.h"
#include "parse/integer.h"

namespace {

/// 单步延迟与对随机基线使用的默认搜索深度；刻意不跟随默认档（默认 5）。
constexpr int kSearchDepth = 4;
/// 每种局面的默认重复次数；p95 在 20 个样本里只等于次大值，加大重复次数才能看清尾巴。
constexpr int kLatencyRepeats = 20;
/// 自对弈总局数；红蓝各一半，降低先手偏差。
constexpr int kGameCount = 40;
/// 单局上限，防止异常局面无限循环；达到上限记为和棋。
constexpr int kMaxPlies = 160;
/// 固定随机种子，保证同一次构建下可复现。
constexpr unsigned int kRandomSeed = 0x5EED2026u;

/// 延迟重复次数的下限：少于这个数 p95 与 max 几乎等价，没有参考价值。
constexpr int kMinRepeats = 5;
/// 搜索深度上限，与 `--param-a depth` 的表驱动范围保持一致。
constexpr int kMaxDepth = 10;

/// 在棋盘上放置一枚棋子；这里只摆坐标，局面合法性由 main 统一校验。
void put_piece(core::GameState& state, std::size_t x, std::size_t y, core::Side side, int id) {
    state.board.at({x, y}) = core::Piece{side, id};
}

/// 开局：6v6 初始布阵，红方掷出 5，轮到红方走子。
core::GameState make_opening_state() {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::Red;
    state.phase = core::Phase::Player1Thinking;
    state.current_dice = 5;
    state.player1_ready = true;
    state.player2_ready = true;

    const std::array<int, core::Board::kChessCount> layout{1, 2, 3, 4, 5, 6};
    state.board.setup_custom(core::Side::Red, layout);
    state.board.setup_custom(core::Side::Blue, layout);
    return state;
}

/// 降级选子：去掉双方 5 号后掷出 5，4/6 两枚都可选，分支因子最大。
core::GameState make_fallback_state() {
    core::GameState state = make_opening_state();
    state.board.at({1, 1}) = core::Piece{core::Side::None, 0};
    state.board.at({3, 3}) = core::Piece{core::Side::None, 0};
    return state;
}

/// 中局：双方各 4 子，红方掷出 3，存在多个可选着法。
core::GameState make_midgame_state() {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::Red;
    state.phase = core::Phase::Player1Thinking;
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

/// 残局：双方各 2 子，红方掷出 2，搜索树明显更窄。
core::GameState make_endgame_state() {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::Red;
    state.phase = core::Phase::Player1Thinking;
    state.current_dice = 2;
    state.player1_ready = true;
    state.player2_ready = true;

    put_piece(state, 2, 1, core::Side::Red, 1);
    put_piece(state, 3, 3, core::Side::Red, 2);
    put_piece(state, 2, 4, core::Side::Blue, 1);
    put_piece(state, 1, 2, core::Side::Blue, 2);
    return state;
}

/// 延迟统计结果；所有时间单位均为毫秒。
struct LatencyStats {
    double min_ms = 0.0;
    double median_ms = 0.0;
    double p95_ms = 0.0;
    double max_ms = 0.0;
};

/// 最近秩百分位；样本已升序排序。
double percentile(const std::vector<double>& sorted, double fraction) {
    if (sorted.empty()) {
        return 0.0;
    }
    const auto rank =
        static_cast<std::size_t>(std::ceil(fraction * static_cast<double>(sorted.size())));
    const std::size_t index = std::min(rank == 0 ? 0 : rank - 1, sorted.size() - 1);
    return sorted[index];
}

/// 命令行选项；默认值就是基准口径（depth 4、20 次重复），不改动默认行为。
struct Options {
    int depth = kSearchDepth;       ///< 搜索深度（固定深度模式下为唯一深度）
    int min_depth = 1;              ///< 迭代加深的起始深度
    long long node_budget = 0;      ///< 节点预算；0 表示不限
    long long time_budget_ms = 0;   ///< 墙钟预算（毫秒）；0 表示不设时限
    int repeats = kLatencyRepeats;  ///< 每个局面的重复次数
    bool no_self_play = false;      ///< 只测延迟，跳过 40 局自对弈
    bool help = false;              ///< 显示帮助
};

/// 解析十进制整数；与交互式命令行共用 `parse::integers` 的严格规则。
[[nodiscard]] bool parse_int(std::string_view text, int& value) {
    const auto values = parse::integers<1>(text);
    if (!values) {
        return false;
    }
    value = (*values)[0];
    return true;
}

/// 打印命令行说明。
void print_usage(std::ostream& out) {
    out << "用法: einstein_benchmark [选项]\n"
        << "\n"
        << "  --depth <1-" << kMaxDepth << ">     每个局面使用的搜索深度（默认 " << kSearchDepth
        << "）\n"
        << "  --min-depth <1-" << kMaxDepth
        << ">  迭代加深的起始深度（默认 1；仅当预算 >0 时生效）\n"
        << "  --node-budget <整数>  一次决策的节点预算，0 表示不限（默认 0）\n"
        << "  --time-budget <毫秒>  一次决策的墙钟预算，0 表示不设时限（默认 0）\n"
        << "  --repeats <整数>      每个局面的重复次数，至少 " << kMinRepeats << "（默认 "
        << kLatencyRepeats << "）\n"
        << "  --no-self-play        只测单步延迟，跳过 40 局自对弈\n"
        << "  --help                显示本说明\n"
        << "\n"
        << "输出四个局面的单步延迟与一拍自对弈；时间只在同一台机器、同样并行度下可比。\n";
}

/// 本工具接受的选项清单；`parse::Args` 用它判定未知选项并拼用法提示。
constexpr std::array<parse::OptionSpec, 8> kOptionSpecs{{
    {"--help", false, ""},
    {"-h", false, ""},
    {"--depth", true, "<n>"},
    {"--repeats", true, "<n>"},
    {"--min-depth", true, "<n>"},
    {"--node-budget", true, "<n>"},
    {"--time-budget", true, "<ms>"},
    {"--no-self-play", false, ""},
}};

/// 解析命令行；失败时把原因写入 error 并返回空。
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
        if (name == "--help" || name == "-h") {
            options.help = true;
            return options;
        }
        if (name == "--depth") {
            int depth = 0;
            if (!parse_int(value, depth) || depth < 1 || depth > kMaxDepth) {
                error = "--depth 必须在 1 到 " + std::to_string(kMaxDepth) + " 之间";
                return std::nullopt;
            }
            options.depth = depth;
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
            options.min_depth = depth;
            continue;
        }
        if (name == "--node-budget") {
            int budget = 0;
            if (!parse_int(value, budget) || budget < 0) {
                error = "--node-budget 不能为负";
                return std::nullopt;
            }
            options.node_budget = budget;
            continue;
        }
        if (name == "--time-budget") {
            int budget = 0;
            if (!parse_int(value, budget) || budget < 0) {
                error = "--time-budget 不能为负";
                return std::nullopt;
            }
            options.time_budget_ms = budget;
            continue;
        }
        if (name == "--no-self-play") {
            options.no_self_play = true;
            continue;
        }
        error = "未知参数: " + std::string(name) + "（可用: " + args.usage() + "）";
        return std::nullopt;
    }
    return options;
}

/// 测量一个局面的单步搜索延迟，并立即打印统计结果。
LatencyStats measure_latency(const core::GameState& state, std::string_view name,
                             const ai::PlayerConfig& config, int repeats) {
    // 先跑一次，排除首次分配/缓存冷启动对样本的干扰。
    [[maybe_unused]] const core::Move warmup = ai::decide_move(state, config);

    std::vector<double> samples;
    samples.reserve(static_cast<std::size_t>(repeats));
    for (int i = 0; i < repeats; ++i) {
        const auto start = std::chrono::steady_clock::now();
        [[maybe_unused]] const core::Move move = ai::decide_move(state, config);
        const auto end = std::chrono::steady_clock::now();
        const std::chrono::duration<double, std::milli> elapsed = end - start;
        samples.push_back(elapsed.count());
    }

    std::sort(samples.begin(), samples.end());
    LatencyStats stats;
    stats.min_ms = samples.front();
    stats.median_ms = percentile(samples, 0.50);
    stats.p95_ms = percentile(samples, 0.95);
    stats.max_ms = samples.back();

    // 额外跑一次取节点数与实际到达深度，只用于校准预算，不计入延迟样本。
    ai::detail::SearchOptions options;
    options.min_depth = config.expectiminimax.min_depth;
    options.max_depth = config.expectiminimax.max_depth;
    options.node_budget = config.expectiminimax.node_budget;
    options.time_budget_ms = config.expectiminimax.time_budget_ms;
    const ai::detail::SearchOutcome probe = ai::detail::choose_expectiminimax(state, options);

    std::cout << std::left << std::setw(10) << name << std::right << std::fixed
              << std::setprecision(2) << " min=" << std::setw(7) << stats.min_ms
              << " median=" << std::setw(7) << stats.median_ms << " p95=" << std::setw(7)
              << stats.p95_ms << " max=" << std::setw(7) << stats.max_ms
              << " ms nodes=" << probe.stats.nodes << " depth=" << probe.stats.depth_reached
              << "\n";
    return stats;
}

/// 期望搜索档与随机档的配对赛；红蓝各一半，骰子序列固定，AI 随机流从批次开始连续推进。
benchmark::MatchResult run_self_play(int depth) {
    benchmark::MatchConfig config;
    config.a = ai::PlayerConfig{ai::SearchKind::Expectiminimax, ai::EvalKind::Race, {}, {}, {}};
    config.a.expectiminimax.max_depth = depth;
    config.b = ai::PlayerConfig{ai::SearchKind::Random, ai::EvalKind::Race, {}, {}, {}};
    config.games = kGameCount;
    config.ai_seed = kRandomSeed;
    config.dice_seed = 0xD1CE0000u;
    config.layouts_a = {benchmark::Layout{1, 2, 3, 4, 5, 6}};
    config.layouts_b = {benchmark::Layout{1, 2, 3, 4, 5, 6}};
    config.max_plies = kMaxPlies;
    config.paired = false;
    config.seed_policy = benchmark::SeedPolicy::Once;
    return benchmark::run_match(config);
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
        const core::GameState opening = make_opening_state();
        const core::GameState fallback = make_fallback_state();
        const core::GameState midgame = make_midgame_state();
        const core::GameState endgame = make_endgame_state();
        core::require_valid_state(opening);
        core::require_valid_state(fallback);
        core::require_valid_state(midgame);
        core::require_valid_state(endgame);

        ai::PlayerConfig config;
        config.search = ai::SearchKind::Expectiminimax;
        config.expectiminimax.max_depth = parsed->depth;
        config.expectiminimax.min_depth = parsed->min_depth;
        config.expectiminimax.node_budget = parsed->node_budget;
        config.expectiminimax.time_budget_ms = parsed->time_budget_ms;

        std::cout << "AI 基准: depth=" << parsed->depth << ", min_depth=" << parsed->min_depth
                  << ", node_budget=" << parsed->node_budget
                  << ", time_budget_ms=" << parsed->time_budget_ms
                  << ", repeats=" << parsed->repeats << "\n";
        measure_latency(opening, "opening", config, parsed->repeats);
        measure_latency(fallback, "fallback", config, parsed->repeats);
        measure_latency(midgame, "midgame", config, parsed->repeats);
        measure_latency(endgame, "endgame", config, parsed->repeats);

        if (parsed->no_self_play) {
            return 0;
        }

        std::cout << "\n自我对弈: 期望搜索对随机, games=" << kGameCount
                  << ", max_plies=" << kMaxPlies << "\n";
        const benchmark::MatchResult stats = run_self_play(parsed->depth);
        const int finished = stats.a_wins + stats.b_wins + stats.draws;
        const double win_rate = finished == 0 ? 0.0
                                              : 100.0 * static_cast<double>(stats.a_wins) /
                                                    static_cast<double>(finished);
        const double average_plies =
            finished == 0 ? 0.0
                          : static_cast<double>(stats.total_plies) / static_cast<double>(finished);
        std::cout << std::fixed << std::setprecision(2) << "search_wins=" << stats.a_wins
                  << " random_wins=" << stats.b_wins << " draws=" << stats.draws
                  << " errors=" << stats.errors << " win_rate=" << win_rate
                  << "% avg_plies=" << average_plies << " total_ms=" << stats.elapsed_ms << "\n";
        return stats.errors == 0 ? 0 : 1;
    } catch (const std::exception& exception) {
        std::cerr << "基准测试失败: " << exception.what() << "\n";
        return 1;
    }
}
