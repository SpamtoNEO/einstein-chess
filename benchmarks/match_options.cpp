/// @file benchmarks/match_options.cpp
/// @brief 解析配对赛选项，校验搜索参数并加载布阵或起始局面。

#include "match_options.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <numeric>
#include <random>
#include <sstream>
#include <string_view>
#include <utility>

#include "ai/ntuple.h"
#include "parse/args.h"
#include "parse/integer.h"
#include "start_position.h"

namespace benchmark {
namespace {

/// @brief 全排列个数：6! 个布阵。
constexpr std::size_t kAllLayouts = 720;

/// @brief 解析 `--layouts-a/--layouts-b` 的取值。
/// @param text 取值，形如 `builtin`、`builtin:4`、`all`、`rand:64`、`file:layouts.txt`
/// @param source 解析结果
/// @param error 失败原因
/// @return 解析成功返回 true
[[nodiscard]] bool parse_layout_source(std::string_view text, LayoutSource& source,
                                       std::string& error) {
    std::size_t colon = text.find(':');
    const std::string_view head =
        text.substr(0, colon == std::string_view::npos ? text.size() : colon);
    const std::string_view tail =
        (colon == std::string_view::npos) ? std::string_view{} : text.substr(colon + 1);
    if (head == "builtin") {
        source.kind = LayoutKind::Builtin;
        source.count = static_cast<int>(benchmark::kDefaultLayouts.size());
        if (tail.empty()) {
            return true;
        }
        int value = 0;
        const auto result = std::from_chars(tail.data(), tail.data() + tail.size(), value);
        if (result.ec != std::errc{} || result.ptr != tail.data() + tail.size() || value < 1 ||
            value > static_cast<int>(benchmark::kDefaultLayouts.size())) {
            error = "builtin 的数量必须在 1 到 " +
                    std::to_string(benchmark::kDefaultLayouts.size()) + " 之间";
            return false;
        }
        source.count = value;
        return true;
    }
    if (head == "all" && tail.empty()) {
        source.kind = LayoutKind::All;
        return true;
    }
    if (head == "rand" && !tail.empty()) {
        int value = 0;
        const auto result = std::from_chars(tail.data(), tail.data() + tail.size(), value);
        if (result.ec != std::errc{} || result.ptr != tail.data() + tail.size() || value < 1 ||
            value > static_cast<int>(kAllLayouts)) {
            error = "rand 的数量必须在 1 到 720 之间";
            return false;
        }
        source.kind = LayoutKind::Random;
        source.count = value;
        return true;
    }
    if (head == "file" && !tail.empty()) {
        source.kind = LayoutKind::File;
        source.path = std::string(tail);
        return true;
    }
    error = "布阵来源只接受 builtin[:N]、all、rand:K、file:路径";
    return false;
}

/// @brief 按来源展开成具体布阵集合。
/// @param source 来源声明
/// @param seed 抽样种子（Random 用；与对局种子相同，保证可复现）
/// @param layouts 输出布阵集合
/// @param error 失败原因
/// @return 成功返回 true
[[nodiscard]] bool load_layouts(const LayoutSource& source, std::uint32_t seed, Layouts& layouts,
                                std::string& error) {
    layouts.clear();
    switch (source.kind) {
        case LayoutKind::Builtin:
            layouts.assign(benchmark::kDefaultLayouts.begin(),
                           benchmark::kDefaultLayouts.begin() + source.count);
            return true;
        case LayoutKind::All: {
            core::Board::Layout ids{};
            std::iota(ids.begin(), ids.end(), 1);
            do {
                layouts.push_back(ids);
            } while (std::next_permutation(ids.begin(), ids.end()));
            return true;
        }
        case LayoutKind::Random: {
            std::vector<std::size_t> indices(kAllLayouts);
            std::iota(indices.begin(), indices.end(), 0);
            std::mt19937 engine(seed);
            std::shuffle(indices.begin(), indices.end(), engine);
            core::Board::Layout ids{};
            std::iota(ids.begin(), ids.end(), 1);
            std::size_t rank = 0;
            do {
                if (std::find(indices.begin(), indices.begin() + source.count, rank) !=
                    indices.begin() + source.count) {
                    layouts.push_back(ids);
                }
                ++rank;
            } while (std::next_permutation(ids.begin(), ids.end()));
            return true;
        }
        case LayoutKind::File: {
            std::ifstream in(source.path);
            if (!in) {
                error = "无法读取布阵文件: " + source.path;
                return false;
            }
            std::string line;
            int line_number = 0;
            while (std::getline(in, line)) {
                ++line_number;
                if (line_number == 1 && line.size() >= 3 && line.substr(0, 3) == "\xEF\xBB\xBF") {
                    line.erase(0, 3);  // 去掉 UTF-8 BOM，记事本保存的文件常带
                }
                if (line.empty() || line[0] == '#') {
                    continue;
                }
                core::Board::Layout layout{};
                if (!parse_layout_text(line, layout)) {
                    error =
                        "布阵文件第 " + std::to_string(line_number) + " 行无效，应为 1-2-3-4-5-6";
                    return false;
                }
                layouts.push_back(layout);
            }
            if (layouts.empty()) {
                error = "布阵文件没有有效布阵: " + source.path;
                return false;
            }
            return true;
        }
    }
    error = "未知的布阵来源";
    return false;
}

// ===== 参数覆盖 =====

/// @brief 一项可覆盖的搜索参数：键、适用算法、取值类型、范围与写入动作。
/// @note 参数校验和帮助中的键名列表共用此表。
struct ParamSpec {
    std::string_view key;                      ///< 命令行里的键名
    std::optional<ai::SearchKind> kind;        ///< 留空表示三种搜索都支持
    bool is_integer;                           ///< true 时拒绝小数
    double min_value;                          ///< 允许的最小值
    double max_value;                          ///< 允许的最大值
    void (*apply)(ai::PlayerConfig&, double);  ///< 把值写进配置
};

void apply_depth(ai::PlayerConfig& config, double value) {
    config.expectiminimax.max_depth = static_cast<int>(value);
}
void apply_min_depth(ai::PlayerConfig& config, double value) {
    config.expectiminimax.min_depth = static_cast<int>(value);
}
void apply_node_budget(ai::PlayerConfig& config, double value) {
    config.expectiminimax.node_budget = static_cast<long long>(value);
}
void apply_time_budget_ms(ai::PlayerConfig& config, double value) {
    config.expectiminimax.time_budget_ms = static_cast<long long>(value);
}
void apply_playouts(ai::PlayerConfig& config, double value) {
    config.mcts.playouts = static_cast<int>(value);
}
void apply_leaf_search_depth(ai::PlayerConfig& config, double value) {
    config.mcts.leaf_search_depth = static_cast<int>(value);
}
void apply_exploration(ai::PlayerConfig& config, double value) {
    config.mcts.exploration = value;
}
void apply_max_nodes(ai::PlayerConfig& config, double value) {
    config.graph.max_nodes = static_cast<int>(value);
}
void apply_endgame(ai::PlayerConfig& config, double value) {
    config.use_endgame_table = value != 0;
}

/// @brief 可覆盖参数表；键名全局唯一，改这里即改命令行契约。
inline constexpr std::array<ParamSpec, 9> kParamSpecs{{
    {"endgame", std::nullopt, true, 0.0, 1.0, &apply_endgame},
    {"depth", ai::SearchKind::Expectiminimax, true, 0.0, 16.0, &apply_depth},
    {"min_depth", ai::SearchKind::Expectiminimax, true, 1.0, 16.0, &apply_min_depth},
    {"node_budget", ai::SearchKind::Expectiminimax, true, 0.0,
     static_cast<double>(ai::kMaxNodeBudget), &apply_node_budget},
    {"time_budget_ms", ai::SearchKind::Expectiminimax, true, 0.0, 10000.0, &apply_time_budget_ms},
    {"playouts", ai::SearchKind::Mcts, true, 1.0, 1000000.0, &apply_playouts},
    {"leaf_search_depth", ai::SearchKind::Mcts, true, 0.0, 8.0, &apply_leaf_search_depth},
    {"exploration", ai::SearchKind::Mcts, false, 0.0, 10.0, &apply_exploration},
    {"max_nodes", ai::SearchKind::Graph, true, 1.0, 2000000.0, &apply_max_nodes},
}};

/// @brief 全部可覆盖键的逗号列表，用于错误消息与帮助。
[[nodiscard]] std::string param_key_choices() {
    std::string text;
    for (std::size_t i = 0; i < kParamSpecs.size(); ++i) {
        if (i != 0) {
            text += ", ";
        }
        text += kParamSpecs[i].key;
    }
    return text;
}

/// @brief 把 `key=value` 应用到一方配置。
/// @param config 目标配置
/// @param item 形如 `depth=6` 的覆盖项
/// @param error 失败原因
/// @return 成功返回 true
[[nodiscard]] bool apply_param(ai::PlayerConfig& config, std::string_view item,
                               std::string& error) {
    const std::size_t equal = item.find('=');
    if (equal == std::string_view::npos || equal == 0) {
        error = "参数覆盖应写成 键=值，例如 depth=6";
        return false;
    }
    const std::string_view key = item.substr(0, equal);
    const std::string_view text = item.substr(equal + 1);
    const ParamSpec* spec = nullptr;
    for (const ParamSpec& candidate : kParamSpecs) {
        if (candidate.key == key) {
            spec = &candidate;
            break;
        }
    }
    if (spec == nullptr) {
        error = "未知参数 " + std::string(key) + "，可用: " + param_key_choices();
        return false;
    }
    if (!spec->kind && !ai::supports_endgame(config.search)) {
        error = "参数 " + std::string(key) + " 只适用于期望搜索、MCTS 和图搜索";
        return false;
    }
    if (spec->kind && config.search != *spec->kind) {
        error = "参数 " + std::string(key) + " 只适用于 " +
                std::string(ai::search_token(*spec->kind)) + "，当前组合是 " +
                std::string(ai::search_token(config.search));
        return false;
    }
    const std::string buffer(text);
    char* end = nullptr;
    const double value = std::strtod(buffer.c_str(), &end);
    if (end != buffer.c_str() + buffer.size() || buffer.empty()) {
        error = "参数 " + std::string(key) + " 需要一个数字";
        return false;
    }
    // strtod 接受 "nan"/"inf"：nan 能通过下面所有比较（NaN 与任何值比较都是假），
    // 于是会一路进入排序与百分位统计。这里显式拒绝非有限值。
    if (!std::isfinite(value)) {
        error = "参数 " + std::string(key) + " 需要有限的数字";
        return false;
    }
    if (spec->is_integer && std::floor(value) != value) {
        error = "参数 " + std::string(key) + " 需要一个整数";
        return false;
    }
    if (value < spec->min_value || value > spec->max_value) {
        std::ostringstream range;
        range << "参数 " << key << " 超出范围 [" << spec->min_value << ", " << spec->max_value
              << "]";
        error = range.str();
        return false;
    }
    spec->apply(config, value);
    return true;
}

/// @brief 搜索算法的可选标记列表。
[[nodiscard]] std::string search_choices() {
    std::string text;
    for (std::size_t i = 0; i < ai::kSearchKinds.size(); ++i) {
        if (i != 0) {
            text += "|";
        }
        text += ai::search_token(ai::kSearchKinds[i]);
    }
    return text;
}

/// @brief 评估函数的可选标记列表。
[[nodiscard]] std::string eval_choices() {
    std::string text;
    for (std::size_t i = 0; i < ai::kEvalKinds.size(); ++i) {
        if (i != 0) {
            text += "|";
        }
        text += ai::eval_token(ai::kEvalKinds[i]);
    }
    return text;
}

/// @brief 内置布阵数量的字符串，供帮助文本使用。
[[nodiscard]] std::string default_layout_count() {
    return std::to_string(benchmark::kDefaultLayouts.size());
}

/// @brief 档位名的可选标记列表。
[[nodiscard]] std::string level_tokens() {
    std::string text;
    for (std::size_t i = 0; i < ai::kLevelPresets.size(); ++i) {
        if (i != 0) {
            text += "|";
        }
        text += ai::kLevelPresets[i].token;
    }
    return text;
}

/// @brief 把 CLI 的档位标记解析成预设组合。
[[nodiscard]] std::optional<ai::PlayerConfig> parse_level(std::string_view token) {
    const auto level = ai::parse_level_token(token);
    if (!level.has_value()) {
        return std::nullopt;
    }
    const ai::PlayerConfig* preset = ai::level_preset(*level);
    if (preset == nullptr) {
        return std::nullopt;
    }
    return *preset;
}

/// @brief 解析十进制整数；与交互式命令行共用 `parse::integers` 的严格规则。
[[nodiscard]] bool parse_int(std::string_view text, int& value) {
    const auto values = parse::integers<1>(text);
    if (!values) {
        return false;
    }
    value = (*values)[0];
    return true;
}

/// @brief 校验一方的权重输入。
/// @param config 该方配置
/// @param weights_text 命令行给的权重路径；空表示用默认权重
/// @param side 出错信息里的方位名（"A" 或 "B"）
/// @param error 失败原因
/// @return 给了权重就必须用 n-tuple 评估；用 n-tuple 时必须能找到权重文件。
/// @note 校验时尚未把权重路径写入配置，因此直接读取命令行选项。
[[nodiscard]] bool check_weights(const ai::PlayerConfig& config, const std::string& weights_text,
                                 std::string_view side, std::string& error) {
    if (config.eval != ai::EvalKind::Ntuple) {
        if (!weights_text.empty()) {
            error = std::string(side) + " 方给了权重文件，但评估不是 ntuple";
            return false;
        }
        return true;
    }
    const std::string path =
        weights_text.empty() ? ai::detail::default_ntuple_weights_path() : weights_text;
    std::error_code ignored;
    if (!std::filesystem::exists(path, ignored)) {
        error = std::string(side) + " 方找不到 ntuple 权重文件: " + path;
        return false;
    }
    return true;
}

/// @brief 解析种子：十进制 32 位无符号整数，与交互式命令行的 `--seed` 同一套规则。
[[nodiscard]] bool parse_seed(std::string_view text, std::uint32_t& value) {
    const auto parsed = parse::uint32(text);
    if (!parsed) {
        return false;
    }
    value = *parsed;
    return true;
}

/// @brief 本工具接受的选项清单；`parse::Args` 用它判定未知选项并拼用法提示。
constexpr std::array<parse::OptionSpec, 20> kOptionSpecs{{
    {"--help", false, ""},
    {"-h", false, ""},
    {"--a", true, "<档位>"},
    {"--b", true, "<档位>"},
    {"--search-a", true, "<算法>"},
    {"--search-b", true, "<算法>"},
    {"--eval-a", true, "<评估>"},
    {"--eval-b", true, "<评估>"},
    {"--weights-a", true, "<路径>"},
    {"--weights-b", true, "<路径>"},
    {"--param-a", true, "<键=值>"},
    {"--param-b", true, "<键=值>"},
    {"--games", true, "<n>"},
    {"--seed", true, "<n>"},
    {"--layouts-a", true, "<来源>"},
    {"--layouts-b", true, "<来源>"},
    {"--start-from", true, "<路径>"},
    {"--max-plies", true, "<n>"},
    {"--csv", true, "<路径>"},
    {"--report", true, "<CSV...>"},
}};

}  // namespace

[[nodiscard]] bool parse_layout_text(std::string_view text, core::Board::Layout& layout) {
    const auto values = parse::separated_integers<core::Board::kPiecesPerSide>(text, '-');
    if (!values.has_value()) {
        return false;
    }
    layout = *values;
    return core::Board::is_valid_layout(layout);
}

[[nodiscard]] std::string describe_layout_source(const LayoutSource& source) {
    switch (source.kind) {
        case LayoutKind::Builtin:
            return "builtin:" + std::to_string(source.count);
        case LayoutKind::All:
            return "all";
        case LayoutKind::Random:
            return "rand:" + std::to_string(source.count);
        case LayoutKind::File:
            return "file:" + source.path;
    }
    return "unknown";
}

void print_usage(std::ostream& out) {
    const Options defaults;
    out << "用法: einstein_match [选项]\n"
        << "\n"
        << "  --a <" << level_tokens() << ">            A 方预设组合\n"
        << "  --b <" << level_tokens() << ">            B 方预设组合\n"
        << "  --search-a <" << search_choices() << ">     A 方搜索算法\n"
        << "  --search-b <" << search_choices() << ">     B 方搜索算法\n"
        << "  --eval-a <" << eval_choices() << ">       A 方静态评估方法\n"
        << "  --eval-b <" << eval_choices() << ">       B 方静态评估方法\n"
        << "  --weights-a <路径>              A 方 n-tuple 权重；省略用默认路径\n"
        << "  --weights-b <路径>              B 方 n-tuple 权重；省略用默认路径\n"
        << "  --param-a <键=值>               覆盖 A 方搜索参数，可重复\n"
        << "  --param-b <键=值>               覆盖 B 方搜索参数，可重复\n"
        << "                                 可用键: " << param_key_choices() << "\n"
        << "                                 三种搜索默认查四子表，endgame=0 关闭，1 开启\n"
        << "  --games <偶数>                  总对局数（默认 " << defaults.games << "）\n"
        << "  --seed <整数>                   骰子与 AI 的基准种子（默认 " << defaults.seed
        << "）\n"
        << "  --layouts-a <来源>              A 方布阵来源（默认 builtin:" << default_layout_count()
        << "）\n"
        << "  --layouts-b <来源>              B 方布阵来源（默认 builtin:" << default_layout_count()
        << "）\n"
        << "                                 来源: builtin[:N]、all、rand:K、file:路径\n"
        << "  --start-from <路径>             从文件里的局面直接开局（每行一个，格式见\n"
        << "                                 benchmarks/start_position.h）；给出后布阵来源不生效\n"
        << "  --max-plies <整数>              单局手数上限（默认 " << defaults.max_plies << "）\n"
        << "  --csv <路径>                    把逐局结果写入 CSV（含逐手耗时）\n"
        << "  --report <CSV...>               只读 CSV，重算并合并汇总，不跑对局\n"
        << "  --help                          显示本说明\n"
        << "\n"
        << "默认 A=" << describe_player(defaults.a) << ", B=" << describe_player(defaults.b) << "\n"
        << "期望搜索设有节点或时间预算时，depth=0 表示不限深度。\n"
        << "每局记录双方 layout id 与每手耗时；单步耗时只在 decide_move 前后计时。\n"
        << "同一配对组的两局共用骰序与 (A, B) 布阵，并交换红蓝；A 方在偶数局执红。\n";
}

[[nodiscard]] std::optional<Options> parse_options(int argc, char** argv, std::string& error) {
    Options options;
    bool has_match_options = false;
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
        if (name != "--report") {
            has_match_options = true;
        }
        if (name == "--a" || name == "--b") {
            const auto preset = parse_level(value);
            if (!preset.has_value()) {
                error = std::string(name) + " 只接受 " + level_tokens();
                return std::nullopt;
            }
            (name == "--a" ? options.a : options.b) = *preset;
            continue;
        }
        if (name == "--search-a" || name == "--search-b") {
            const auto kind = ai::parse_search_token(value);
            if (!kind.has_value()) {
                error = std::string(name) + " 只接受 " + search_choices();
                return std::nullopt;
            }
            (name == "--search-a" ? options.a.search : options.b.search) = *kind;
            continue;
        }
        if (name == "--eval-a" || name == "--eval-b") {
            const auto kind = ai::parse_eval_token(value);
            if (!kind.has_value()) {
                error = std::string(name) + " 只接受 " + eval_choices();
                return std::nullopt;
            }
            (name == "--eval-a" ? options.a.eval : options.b.eval) = *kind;
            continue;
        }
        if (name == "--weights-a" || name == "--weights-b") {
            if (value.empty()) {
                error = std::string(name) + " 需要一个文件路径";
                return std::nullopt;
            }
            (name == "--weights-a" ? options.weights_a : options.weights_b) = std::string(value);
            continue;
        }
        if (name == "--param-a" || name == "--param-b") {
            if (value.empty()) {
                error = std::string(name) + " 需要一个 键=值";
                return std::nullopt;
            }
            (name == "--param-a" ? options.params_a : options.params_b).emplace_back(value);
            continue;
        }
        if (name == "--games") {
            int value_int = 0;
            if (!parse_int(value, value_int) || value_int <= 0) {
                error = "--games 需要一个正整数";
                return std::nullopt;
            }
            if (value_int % 2 != 0) {
                error = "--games 必须是偶数";
                return std::nullopt;
            }
            if (value_int > kMaxGames) {
                error = "--games 不能超过 " + std::to_string(kMaxGames);
                return std::nullopt;
            }
            options.games = value_int;
            continue;
        }
        if (name == "--seed") {
            std::uint32_t seed = 0;
            if (!parse_seed(value, seed)) {
                error = "--seed 需要一个 32 位无符号整数";
                return std::nullopt;
            }
            options.seed = seed;
            continue;
        }
        if (name == "--layouts-a" || name == "--layouts-b") {
            LayoutSource source;
            if (!parse_layout_source(value, source, error)) {
                return std::nullopt;
            }
            (name == "--layouts-a" ? options.layouts_a : options.layouts_b) = source;
            continue;
        }
        if (name == "--start-from") {
            options.start_from = std::string(value);
            if (options.start_from.empty()) {
                error = "--start-from 需要一个文件路径";
                return std::nullopt;
            }
            continue;
        }
        if (name == "--max-plies") {
            int value_int = 0;
            if (!parse_int(value, value_int) || value_int <= 0) {
                error = "--max-plies 需要一个正整数";
                return std::nullopt;
            }
            if (value_int > kMaxPlies) {
                error = "--max-plies 不能超过 " + std::to_string(kMaxPlies);
                return std::nullopt;
            }
            options.max_plies = value_int;
            continue;
        }
        if (name == "--csv") {
            options.csv_path = std::string(value);
            if (options.csv_path.empty()) {
                error = "--csv 需要一个文件路径";
                return std::nullopt;
            }
            continue;
        }
        if (name == "--report") {
            // 报告模式接受多个 CSV 路径，遇到下一个选项就停止。
            options.report_paths.emplace_back(value);
            std::string_view extra;
            while (args.take_positional(extra)) {
                options.report_paths.emplace_back(extra);
            }
            continue;
        }
        error = "未知参数: " + std::string(name) + "（可用: " + args.usage() + "）";
        return std::nullopt;
    }
    if (!options.report_paths.empty() && has_match_options) {
        error = "--report 不能与开赛或写入选项混用";
        return std::nullopt;
    }
    for (const std::string& item : options.params_a) {
        if (!apply_param(options.a, item, error)) {
            return std::nullopt;
        }
    }
    for (const std::string& item : options.params_b) {
        if (!apply_param(options.b, item, error)) {
            return std::nullopt;
        }
    }
    for (const auto* player : {&options.a, &options.b}) {
        const std::string side = player == &options.a ? "A" : "B";
        const auto& search = player->expectiminimax;
        if (!search.valid_depth()) {
            error = side + (search.max_depth == 0 ? " 方 depth=0 时必须设置节点或时间预算"
                                                  : " 方 min_depth 不能超过 depth");
            return std::nullopt;
        }
        if (player->mcts.exploration <= 0.0) {
            error = side + " 方 exploration 必须大于 0";
            return std::nullopt;
        }
        if (!ai::is_valid_player_config(*player)) {
            error = side + " 方组合非法：随机、贪婪与防守只能使用竞速表评估";
            return std::nullopt;
        }
    }
    if (!check_weights(options.a, options.weights_a, "A", error) ||
        !check_weights(options.b, options.weights_b, "B", error)) {
        return std::nullopt;
    }
    return options;
}

[[nodiscard]] std::string describe_player(const ai::PlayerConfig& config) {
    std::ostringstream out;
    out << std::setprecision(std::numeric_limits<double>::max_digits10)
        << ai::search_token(config.search);
    switch (config.search) {
        case ai::SearchKind::Random:
            break;
        case ai::SearchKind::Expectiminimax:
            if (config.expectiminimax.has_budget()) {
                out << "(id=" << config.expectiminimax.min_depth << "..";
                if (config.expectiminimax.max_depth == 0) {
                    out << '*';
                } else {
                    out << config.expectiminimax.max_depth;
                }
                if (config.expectiminimax.node_budget > 0) {
                    out << ",nodes=" << config.expectiminimax.node_budget;
                }
                if (config.expectiminimax.time_budget_ms > 0) {
                    out << ",ms=" << config.expectiminimax.time_budget_ms;
                }
                out << ')';
            } else {
                out << "(depth=" << config.expectiminimax.max_depth << ')';
            }
            break;
        case ai::SearchKind::Mcts:
            out << "(playouts=" << config.mcts.playouts << ",leaf=" << config.mcts.leaf_search_depth
                << ",explore=" << config.mcts.exploration << ')';
            break;
        case ai::SearchKind::Graph:
            out << "(nodes=" << config.graph.max_nodes << ')';
            break;
        case ai::SearchKind::Greedy:
        case ai::SearchKind::Defense:
            break;
    }
    out << '+' << ai::eval_token(config.eval);
    if (config.endgame_enabled()) {
        out << "+endgame4";
    }
    return out.str();
}

bool configure_match(const Options& options, MatchConfig& config, std::string& error) {
    config.a = options.a;
    config.b = options.b;
    config.a.weights_path =
        options.weights_a.empty() ? std::string_view{} : std::string_view(options.weights_a);
    config.b.weights_path =
        options.weights_b.empty() ? std::string_view{} : std::string_view(options.weights_b);
    config.games = options.games;
    config.ai_seed = options.seed;
    config.dice_seed = options.seed;
    config.max_plies = options.max_plies;
    if (!options.start_from.empty()) {
        return load_starts(options.start_from, config.starts, error);
    }
    return load_layouts(options.layouts_a, config.ai_seed, config.layouts_a, error) &&
           load_layouts(options.layouts_b, config.ai_seed, config.layouts_b, error);
}

}  // namespace benchmark
