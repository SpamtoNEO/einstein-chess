/// @file benchmarks/ai_match.cpp
/// @brief 两档 AI 的棋力匹配赛命令行入口：配对红蓝、固定种子、输出胜率与置信区间。
///
/// 本目标只做同一次构建内的相对棋力测量，不读取存档、不启动 GUI、不写数据库。
/// 统计口径与协议见 docs/MATCH.md。

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "ai/ai.h"
#include "core/board.h"
#include "core/types.h"
#include "match_runner.h"

namespace {

/// 默认总对局数；偶数才满足配对协议。
constexpr int kDefaultGames = 200;
/// 默认基准种子；骰子与 AI 随机源共用这个值。
constexpr std::uint32_t kDefaultSeed = 2026;
/// 默认使用前 8 个内置布阵。
constexpr int kDefaultLayoutCount = 8;
/// 默认单局手数上限。
constexpr int kDefaultMaxPlies = 160;
/// 95% 置信区间的正态分位数。
constexpr double kZ95 = 1.96;

/// 内置布阵集合：每项都是 1~6 的排列，覆盖对称、逆序与交错排列。
constexpr std::array<benchmark::Layout, 8> kLayouts{{
    {1, 2, 3, 4, 5, 6},
    {6, 5, 4, 3, 2, 1},
    {1, 3, 5, 2, 4, 6},
    {6, 4, 2, 5, 3, 1},
    {2, 1, 4, 3, 6, 5},
    {5, 6, 3, 4, 1, 2},
    {1, 4, 2, 5, 3, 6},
    {6, 3, 5, 2, 4, 1},
}};

/// @brief 命令行选项。
struct Options {
    ai::Level a = ai::Level::Search;         ///< A 方档位
    ai::Level b = ai::Level::Search;         ///< B 方档位
    int games = kDefaultGames;               ///< 总对局数
    std::uint32_t seed = kDefaultSeed;       ///< 骰子与 AI 的基准种子
    int layout_count = kDefaultLayoutCount;  ///< 使用前几个内置布阵
    int max_plies = kDefaultMaxPlies;        ///< 单局手数上限
    std::string csv_path;                    ///< 逐局 CSV 输出路径；空表示不写
    bool help = false;                       ///< 是否只打印帮助
};

/// @brief 把 ASCII 字母转成小写，供档位名与参数名比较。
[[nodiscard]] std::string lower_ascii(std::string_view text) {
    std::string result(text);
    for (char& ch : result) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return result;
}

/// @brief 解析档位名或编号；无法识别时返回空。
[[nodiscard]] std::optional<ai::Level> parse_level(std::string_view text) {
    const std::string lower = lower_ascii(text);
    if (lower == "random" || lower == "0") {
        return ai::Level::Random;
    }
    if (lower == "search" || lower == "1") {
        return ai::Level::Search;
    }
    return std::nullopt;
}

/// @brief 解析十进制整数；失败、越界或带多余字符时返回 false。
[[nodiscard]] bool parse_int(std::string_view text, int& value) {
    if (text.empty()) {
        return false;
    }
    int parsed = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (ec != std::errc{} || ptr != text.data() + text.size()) {
        return false;
    }
    value = parsed;
    return true;
}

/// @brief 解析无符号种子，支持十进制与 0x 前缀；负数与越界返回 false。
[[nodiscard]] bool parse_seed(std::string_view text, std::uint32_t& value) {
    if (text.empty() || text.front() == '-') {
        return false;
    }
    std::string_view digits = text;
    int base = 10;
    if (digits.size() >= 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) {
        digits.remove_prefix(2);
        base = 16;
    }
    if (digits.empty()) {
        return false;
    }
    std::uint32_t parsed = 0;
    const auto [ptr, ec] =
        std::from_chars(digits.data(), digits.data() + digits.size(), parsed, base);
    if (ec != std::errc{} || ptr != digits.data() + digits.size()) {
        return false;
    }
    value = parsed;
    return true;
}

/// @brief 打印命令行说明。
void print_usage(std::ostream& out) {
    out << "用法: einstein_match [选项]\n"
        << "\n"
        << "  --a <random|search>   A 方档位（默认 search）\n"
        << "  --b <random|search>   B 方档位（默认 search）\n"
        << "  --games <偶数>        总对局数（默认 " << kDefaultGames << "）\n"
        << "  --seed <整数>         骰子与 AI 的基准种子，支持 0x 前缀（默认 " << kDefaultSeed
        << "）\n"
        << "  --layouts <1-" << kLayouts.size() << ">  使用前 N 个内置布阵（默认 "
        << kDefaultLayoutCount << "）\n"
        << "  --max-plies <整数>    单局手数上限（默认 " << kDefaultMaxPlies << "）\n"
        << "  --csv <路径>          把逐局结果写入 CSV\n"
        << "  --help                显示本说明\n"
        << "\n"
        << "同一配对组的两局共用骰序与布阵，并交换红蓝；A 方在偶数局执红。\n";
}

/// @brief 解析命令行；失败时把原因写入 error 并返回空。
[[nodiscard]] std::optional<Options> parse_options(int argc, char** argv, std::string& error) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            options.help = true;
            return options;
        }
        if (arg == "--a" || arg == "--b") {
            if (i + 1 >= argc) {
                error = std::string(arg) + " 缺少值";
                return std::nullopt;
            }
            const auto level = parse_level(argv[++i]);
            if (!level.has_value()) {
                error = std::string(arg) + " 只接受 random 或 search";
                return std::nullopt;
            }
            if (arg == "--a") {
                options.a = *level;
            } else {
                options.b = *level;
            }
            continue;
        }
        if (arg == "--games") {
            if (i + 1 >= argc) {
                error = "--games 缺少值";
                return std::nullopt;
            }
            int value = 0;
            if (!parse_int(argv[++i], value) || value <= 0) {
                error = "--games 需要一个正整数";
                return std::nullopt;
            }
            if (value % 2 != 0) {
                error = "--games 必须是偶数";
                return std::nullopt;
            }
            options.games = value;
            continue;
        }
        if (arg == "--seed") {
            if (i + 1 >= argc) {
                error = "--seed 缺少值";
                return std::nullopt;
            }
            std::uint32_t value = 0;
            if (!parse_seed(argv[++i], value)) {
                error = "--seed 需要一个 32 位无符号整数";
                return std::nullopt;
            }
            options.seed = value;
            continue;
        }
        if (arg == "--layouts") {
            if (i + 1 >= argc) {
                error = "--layouts 缺少值";
                return std::nullopt;
            }
            int value = 0;
            if (!parse_int(argv[++i], value) || value < 1 ||
                value > static_cast<int>(kLayouts.size())) {
                error = "--layouts 必须在 1 到 " + std::to_string(kLayouts.size()) + " 之间";
                return std::nullopt;
            }
            options.layout_count = value;
            continue;
        }
        if (arg == "--max-plies") {
            if (i + 1 >= argc) {
                error = "--max-plies 缺少值";
                return std::nullopt;
            }
            int value = 0;
            if (!parse_int(argv[++i], value) || value <= 0) {
                error = "--max-plies 需要一个正整数";
                return std::nullopt;
            }
            options.max_plies = value;
            continue;
        }
        if (arg == "--csv") {
            if (i + 1 >= argc) {
                error = "--csv 缺少值";
                return std::nullopt;
            }
            options.csv_path = argv[++i];
            if (options.csv_path.empty()) {
                error = "--csv 需要一个文件路径";
                return std::nullopt;
            }
            continue;
        }
        error = "未知参数: " + std::string(arg);
        return std::nullopt;
    }
    return options;
}

/// @brief 档位的稳定英文标记，供命令行输出与 CSV 使用。
[[nodiscard]] std::string_view level_token(ai::Level level) noexcept {
    switch (level) {
        case ai::Level::Random:
            return "random";
        case ai::Level::Search:
            return "search";
    }
    return "unknown";
}

/// @brief 把种子格式化成带 0x 前缀的大写十六进制。
[[nodiscard]] std::string seed_text(std::uint32_t seed) {
    std::ostringstream out;
    out << "0x" << std::hex << std::uppercase << seed;
    return out.str();
}

/// @brief 把布阵格式化成 `1-2-3-4-5-6` 形式，便于 CSV 单列保存。
[[nodiscard]] std::string layout_text(const benchmark::Layout& layout) {
    std::ostringstream out;
    for (std::size_t i = 0; i < layout.size(); ++i) {
        if (i != 0) {
            out << '-';
        }
        out << layout[i];
    }
    return out.str();
}

/// @brief 按 CSV 规则转义：含逗号、引号或换行时整体加引号，内部引号翻倍。
[[nodiscard]] std::string csv_escape(std::string_view text) {
    if (text.find_first_of(",\"\n\r") == std::string_view::npos) {
        return std::string(text);
    }
    std::string escaped;
    escaped.reserve(text.size() + 2);
    escaped.push_back('"');
    for (const char ch : text) {
        if (ch == '"') {
            escaped.push_back('"');
        }
        escaped.push_back(ch);
    }
    escaped.push_back('"');
    return escaped;
}

/// @brief 二项比例的 Wilson 95% 置信区间。
struct Interval {
    double low = 0.0;   ///< 下界
    double high = 0.0;  ///< 上界
};

[[nodiscard]] Interval wilson_interval(int successes, int trials) noexcept {
    if (trials <= 0) {
        return {};
    }
    const double n = static_cast<double>(trials);
    const double p = static_cast<double>(successes) / n;
    const double z2 = kZ95 * kZ95;
    const double denominator = 1.0 + z2 / n;
    const double center = (p + z2 / (2.0 * n)) / denominator;
    const double margin = kZ95 * std::sqrt(p * (1.0 - p) / n + z2 / (4.0 * n * n)) / denominator;
    return {std::max(0.0, center - margin), std::min(1.0, center + margin)};
}

/// @brief 打印批次汇总；有效对局为 0 时不计算比例。
void print_summary(const benchmark::MatchConfig& config, const benchmark::MatchResult& result) {
    const int valid = config.games - result.errors;
    std::cout << "AI 匹配: A=" << ai::level_name(config.a) << " (" << level_token(config.a)
              << "), B=" << ai::level_name(config.b) << " (" << level_token(config.b) << ")\n";
    std::cout << "games=" << config.games << ", seed=" << seed_text(config.ai_seed)
              << ", layouts=" << config.layouts.size() << ", max_plies=" << config.max_plies
              << ", paired=" << (config.paired ? "是" : "否") << ", seed_policy="
              << (config.seed_policy == benchmark::SeedPolicy::Once ? "整批" : "每组") << "\n";
    std::cout << "A 胜=" << result.a_wins << ", B 胜=" << result.b_wins << ", 和=" << result.draws
              << ", 异常=" << result.errors << "\n";
    if (valid <= 0) {
        std::cout << "没有有效对局，无法计算胜率\n";
        return;
    }
    const double win_rate = 100.0 * static_cast<double>(result.a_wins) / valid;
    const double score = 100.0 * (static_cast<double>(result.a_wins) + 0.5 * result.draws) / valid;
    const Interval interval = wilson_interval(result.a_wins, valid);
    std::cout << std::fixed << std::setprecision(2) << "A 胜率=" << win_rate << "% (95% CI "
              << 100.0 * interval.low << "% ~ " << 100.0 * interval.high << "%), A 得分率=" << score
              << "%, 平均手数=" << static_cast<double>(result.total_plies) / config.games
              << ", 总耗时=" << result.elapsed_ms << " ms\n";
}

/// @brief 把逐局记录写成 CSV；打开或写入失败时抛出 runtime_error。
void write_csv(const std::string& path, const benchmark::MatchConfig& config,
               const benchmark::MatchResult& result) {
    std::ofstream out(path);
    if (!out) {
        throw std::runtime_error("无法写入 CSV 文件: " + path);
    }
    out << "game,group,ai_seed,dice_seed,layout,a_side,winner,plies,aborted,hit_ply_limit,error\n";
    for (const benchmark::GameRecord& game : result.games) {
        const benchmark::Layout& layout = config.layouts[game.layout_index];
        out << game.index << ',' << game.group << ',' << game.ai_seed << ',' << game.dice_seed
            << ',' << layout_text(layout) << ',' << benchmark::side_token(game.a_side) << ','
            << benchmark::side_token(game.winner) << ',' << game.plies << ','
            << (game.aborted ? 1 : 0) << ',' << (game.hit_ply_limit ? 1 : 0) << ','
            << csv_escape(game.error) << '\n';
    }
    if (!out) {
        throw std::runtime_error("写入 CSV 失败: " + path);
    }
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

    benchmark::MatchConfig config;
    config.a = parsed->a;
    config.b = parsed->b;
    config.games = parsed->games;
    config.ai_seed = parsed->seed;
    config.dice_seed = parsed->seed;
    config.layouts.assign(kLayouts.begin(), kLayouts.begin() + parsed->layout_count);
    config.max_plies = parsed->max_plies;
    config.paired = true;
    config.seed_policy = benchmark::SeedPolicy::PerGame;

    try {
        const benchmark::MatchResult result = benchmark::run_match(config);
        print_summary(config, result);
        if (!parsed->csv_path.empty()) {
            write_csv(parsed->csv_path, config, result);
        }
        return result.errors == 0 ? 0 : 1;
    } catch (const std::exception& exception) {
        std::cerr << "匹配失败: " << exception.what() << "\n";
        return 1;
    }
}
