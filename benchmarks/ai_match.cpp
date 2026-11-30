/// @file benchmarks/ai_match.cpp
/// @brief 两方 AI 的棋力匹配赛命令行入口：配对红蓝、固定种子、输出胜率与置信区间。
///
/// 本目标只做同一次构建内的相对棋力测量，不读取存档、不启动 GUI、不写数据库。
/// 统计口径与协议见 docs/MATCH.md。

#include <algorithm>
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
#include <utility>

#include "ai/ai.h"
#include "match_runner.h"

namespace {

/// 95% 置信区间的正态分位数。
constexpr double kZ95 = 1.96;

/// @brief 命令行选项；默认值直接复用匹配执行器的默认配置。
struct Options {
    benchmark::PlayerSpec a;                       ///< A 方搜索 + 评估组合
    benchmark::PlayerSpec b;                       ///< B 方搜索 + 评估组合
    int games = benchmark::kDefaultGames;          ///< 总对局数
    std::uint32_t seed = benchmark::kDefaultSeed;  ///< 骰子与 AI 的基准种子
    int layout_count = static_cast<int>(benchmark::kDefaultLayouts.size());  ///< 内置布阵数
    int max_plies = benchmark::kDefaultMaxPlies;                             ///< 单局手数上限
    std::string csv_path;  ///< 逐局 CSV 输出路径；空表示不写
    bool help = false;     ///< 是否只打印帮助
};

/// @brief 把旧档位映射成“搜索 + 评估”组合，保留 `--a/--b` 的兼容用法。
[[nodiscard]] benchmark::PlayerSpec spec_from_level(ai::Level level) {
    switch (level) {
        case ai::Level::Random:
            return {benchmark::SearchKind::Random, benchmark::EvalKind::Race, {}};
        case ai::Level::Search:
            return {benchmark::SearchKind::Expectiminimax, benchmark::EvalKind::Race, {}};
        case ai::Level::Mcts:
            return {benchmark::SearchKind::Mcts, benchmark::EvalKind::Race, {}};
        case ai::Level::MctsNtuple:
            return {benchmark::SearchKind::Mcts, benchmark::EvalKind::Ntuple, {}};
    }
    throw std::invalid_argument("未知的 AI 档位");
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

/// @brief 解析档位 token 或整数编号；无法识别时返回空。
[[nodiscard]] std::optional<ai::Level> parse_level(std::string_view text) {
    if (const auto token = ai::parse_level_token(text)) {
        return token;
    }
    int value = 0;
    if (!parse_int(text, value)) {
        return std::nullopt;
    }
    const auto level = static_cast<ai::Level>(value);
    if (!ai::is_valid_level(level)) {
        return std::nullopt;
    }
    return level;
}

/// @brief 把 kLevelInfos 的 token 拼成帮助里的候选列表。
[[nodiscard]] std::string level_tokens() {
    std::string result;
    for (const ai::LevelInfo& info : ai::kLevelInfos) {
        if (!result.empty()) {
            result += '|';
        }
        result += info.token;
    }
    return result;
}

/// @brief 把 kLevelInfos 的 token 与展示名拼成错误提示。
[[nodiscard]] std::string level_choices() {
    std::string result;
    for (const ai::LevelInfo& info : ai::kLevelInfos) {
        if (!result.empty()) {
            result += "、";
        }
        result += std::string(info.token) + "（" + std::string(info.name) + "）";
    }
    return result;
}

/// @brief 把搜索算法 token 拼成帮助里的候选列表。
[[nodiscard]] std::string search_tokens() {
    std::string result;
    for (const benchmark::SearchKind kind : benchmark::kSearchKinds) {
        if (!result.empty()) {
            result += '|';
        }
        result += benchmark::search_token(kind);
    }
    return result;
}

/// @brief 把评估函数 token 拼成帮助里的候选列表。
[[nodiscard]] std::string eval_tokens() {
    std::string result;
    for (const benchmark::EvalKind kind : benchmark::kEvalKinds) {
        if (!result.empty()) {
            result += '|';
        }
        result += benchmark::eval_token(kind);
    }
    return result;
}

/// @brief 把搜索算法 token 与展示名拼成错误提示。
[[nodiscard]] std::string search_choices() {
    std::string result;
    for (const benchmark::SearchKind kind : benchmark::kSearchKinds) {
        if (!result.empty()) {
            result += "、";
        }
        result += std::string(benchmark::search_token(kind));
        if (kind == benchmark::SearchKind::Expectiminimax) {
            result += "（期望搜索）";
        } else if (kind == benchmark::SearchKind::Mcts) {
            result += "（蒙特卡洛树搜索）";
        } else {
            result += "（随机）";
        }
    }
    return result;
}

/// @brief 把评估函数 token 与展示名拼成错误提示。
[[nodiscard]] std::string eval_choices() {
    std::string result;
    for (const benchmark::EvalKind kind : benchmark::kEvalKinds) {
        if (!result.empty()) {
            result += "、";
        }
        result += std::string(benchmark::eval_token(kind));
        result += (kind == benchmark::EvalKind::Race) ? "（竞速表）" : "（n-tuple）";
    }
    return result;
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

/// @brief 打印命令行说明；默认值取自 Options，避免与执行器配置分叉。
void print_usage(std::ostream& out) {
    const Options defaults;
    out << "用法: einstein_match [选项]\n"
        << "\n"
        << "  --a <" << level_tokens() << ">   A 方预设组合（兼容旧用法）\n"
        << "  --b <" << level_tokens() << ">   B 方预设组合（兼容旧用法）\n"
        << "  --search-a <" << search_tokens() << ">  A 方搜索算法\n"
        << "  --search-b <" << search_tokens() << ">  B 方搜索算法\n"
        << "  --eval-a <" << eval_tokens() << ">     A 方叶节点评估\n"
        << "  --eval-b <" << eval_tokens() << ">     B 方叶节点评估\n"
        << "  --weights-a <路径>    A 方 n-tuple 权重；省略用默认路径\n"
        << "  --weights-b <路径>    B 方 n-tuple 权重；省略用默认路径\n"
        << "  --games <偶数>        总对局数（默认 " << defaults.games << "）\n"
        << "  --seed <整数>         骰子与 AI 的基准种子，支持 0x 前缀（默认 " << defaults.seed
        << "）\n"
        << "  --layouts <1-" << benchmark::kDefaultLayouts.size()
        << ">      使用前 N 个内置布阵（默认 " << defaults.layout_count << "）\n"
        << "  --max-plies <整数>    单局手数上限（默认 " << defaults.max_plies << "）\n"
        << "  --csv <路径>          把逐局结果写入 CSV\n"
        << "  --help                显示本说明\n"
        << "\n"
        << "默认 A=" << benchmark::player_name(defaults.a)
        << ", B=" << benchmark::player_name(defaults.b) << "。\n"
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
                error = std::string(arg) + " 只接受 " + level_choices();
                return std::nullopt;
            }
            if (arg == "--a") {
                options.a = spec_from_level(*level);
            } else {
                options.b = spec_from_level(*level);
            }
            continue;
        }
        if (arg == "--search-a" || arg == "--search-b") {
            if (i + 1 >= argc) {
                error = std::string(arg) + " 缺少值";
                return std::nullopt;
            }
            const auto kind = benchmark::parse_search_kind(argv[++i]);
            if (!kind.has_value()) {
                error = std::string(arg) + " 只接受 " + search_choices();
                return std::nullopt;
            }
            if (arg == "--search-a") {
                options.a.search = *kind;
            } else {
                options.b.search = *kind;
            }
            continue;
        }
        if (arg == "--eval-a" || arg == "--eval-b") {
            if (i + 1 >= argc) {
                error = std::string(arg) + " 缺少值";
                return std::nullopt;
            }
            const auto kind = benchmark::parse_eval_kind(argv[++i]);
            if (!kind.has_value()) {
                error = std::string(arg) + " 只接受 " + eval_choices();
                return std::nullopt;
            }
            if (arg == "--eval-a") {
                options.a.eval = *kind;
            } else {
                options.b.eval = *kind;
            }
            continue;
        }
        if (arg == "--weights-a" || arg == "--weights-b") {
            if (i + 1 >= argc) {
                error = std::string(arg) + " 缺少值";
                return std::nullopt;
            }
            std::string path = argv[++i];
            if (path.empty()) {
                error = std::string(arg) + " 需要一个文件路径";
                return std::nullopt;
            }
            if (arg == "--weights-a") {
                options.a.weights_path = std::move(path);
            } else {
                options.b.weights_path = std::move(path);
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
                value > static_cast<int>(benchmark::kDefaultLayouts.size())) {
                error = "--layouts 必须在 1 到 " +
                        std::to_string(benchmark::kDefaultLayouts.size()) + " 之间";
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
    if (!benchmark::is_valid_player(options.a)) {
        error = "A 方组合非法：随机档只能使用竞速表评估";
        return std::nullopt;
    }
    if (!benchmark::is_valid_player(options.b)) {
        error = "B 方组合非法：随机档只能使用竞速表评估";
        return std::nullopt;
    }
    return options;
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
    std::cout << "AI 匹配: A=" << benchmark::player_name(config.a)
              << ", B=" << benchmark::player_name(config.b) << "\n";
    std::cout << "局数=" << config.games << ", 种子=" << seed_text(config.ai_seed)
              << ", 布阵=" << config.layouts.size() << ", 手数上限=" << config.max_plies
              << ", 配对=" << (config.paired ? "是" : "否")
              << ", 播种=" << (config.seed_policy == benchmark::SeedPolicy::Once ? "整批" : "每组")
              << "\n";
    std::cout << "A 胜=" << result.a_wins << ", B 胜=" << result.b_wins << ", 和=" << result.draws
              << ", 异常=" << result.errors << "\n";
    if (valid <= 0) {
        std::cout << "没有有效对局，无法计算胜率\n";
        return;
    }
    const double win_rate = 100.0 * static_cast<double>(result.a_wins) / valid;
    const double score = 100.0 * (static_cast<double>(result.a_wins) + 0.5 * result.draws) / valid;
    const Interval interval = wilson_interval(result.a_wins, valid);
    std::cout << std::fixed << std::setprecision(2) << "A 胜率=" << win_rate << "% (95% 置信区间 "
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
    config.layouts.resize(static_cast<std::size_t>(parsed->layout_count));
    std::copy_n(benchmark::kDefaultLayouts.begin(), parsed->layout_count, config.layouts.begin());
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
