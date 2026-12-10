/// @file benchmarks/ai_match.cpp
/// @brief 两方 AI 的配对自对弈命令行工具。
///
/// 为什么存在：算法改动是否真的更强，只能靠配对自对弈定量。这个工具负责
/// 把“谁对谁、什么布阵、什么参数、多少局”固定下来，并把每次结果落成可重算的 CSV。
///
/// 设计要点：
/// - 参数覆盖走表驱动（`--param-a k=v`），新增搜索参数只需在 kParamSpecs 登记一行，
///   校验、错误消息与测试会自动覆盖。
/// - 布阵是一个“来源”（内置 / 全部 720 / 随机抽样 / 文件），逐局记录双方 layout id，
///   因此布局实验可以复用同一个工具，不需要专用程序。
/// - 单步耗时始终记录（只在 decide_move 前后取时钟）：延迟数据的价值远大于两次计时的开销。
/// - CSV 是唯一记录：第一行 `# spec:` 写清本次配置，每局一行，每手耗时存在 ms_moves 列，
///   因此 `--report` 能从 CSV 精确重算任何分位数，分片跑的结果也能直接合并。
///
/// 顶层交互：
/// - 写模式（默认）：跑对局 → 打印汇总 → 可选写 CSV。
/// - 报告模式（`--report a.csv b.csv ...`）：只读 CSV、重算并合并汇总，不跑对局。

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ai/ai.h"
#include "ai/ntuple.h"
#include "core/types.h"
#include "match_runner.h"
#include "parse/args.h"
#include "parse/integer.h"
#include "start_position.h"

namespace {

using benchmark::Layout;
using benchmark::Layouts;

/// @brief 95% 双侧正态分位数，用于 Wilson 区间。
constexpr double kZ95 = 1.96;

/// @brief 全排列个数：6! 个布阵。
constexpr std::size_t kAllLayouts = 720;

// ===== 布局来源 =====

/// @brief 布阵集合的来源。
enum class LayoutKind {
    Builtin,  ///< 内置 8 个典型排列
    All,      ///< 全部 720 个排列，顺序固定，下标即 layout id
    Random,   ///< 用与对局相同的种子抽样，可复现
    File,     ///< 从文件读取，每行一个布阵
};

/// @brief 一个布阵来源的声明；由命令行解析得到，使用时才展开成具体布阵。
struct LayoutSource {
    LayoutKind kind = LayoutKind::Builtin;                            ///< 来源类型
    int count = static_cast<int>(benchmark::kDefaultLayouts.size());  ///< Builtin/Random 的数量
    std::string path;                                                 ///< File 的文件路径
};

/// @brief 把布阵格式化成 `1-2-3-4-5-6` 形式，便于 CSV 单列保存。
[[nodiscard]] std::string layout_text(const Layout& layout) {
    std::ostringstream out;
    for (std::size_t i = 0; i < layout.size(); ++i) {
        if (i != 0) {
            out << '-';
        }
        out << layout[i];
    }
    return out.str();
}

/// @brief 解析 `1-2-3-4-5-6` 形式的布阵。
/// @param text 待解析文本
/// @param layout 解析结果
/// @return 恰好 6 个 1~6 的整数时返回 true
[[nodiscard]] bool parse_layout_text(std::string_view text, Layout& layout) {
    const auto values = parse::separated_integers<core::Board::kChessCount>(text, '-');
    if (!values.has_value()) {
        return false;
    }
    layout = *values;
    return benchmark::is_valid_layout(layout);
}

/// @brief 把来源声明格式化成 spec 行里的短标记。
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
            Layout ids{};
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
            Layout ids{};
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
                Layout layout{};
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
/// @note 新增参数只在这里登记一行；命令行解析、错误消息与测试都由这张表驱动。
struct ParamSpec {
    std::string_view key;                      ///< 命令行里的键名
    ai::SearchKind kind;                       ///< 只对哪种搜索算法有效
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

/// @brief 可覆盖参数表；键名全局唯一，改这里即改命令行契约。
inline constexpr std::array<ParamSpec, 8> kParamSpecs{{
    {"depth", ai::SearchKind::Expectiminimax, true, 1.0, 16.0, &apply_depth},
    {"min_depth", ai::SearchKind::Expectiminimax, true, 1.0, 16.0, &apply_min_depth},
    {"node_budget", ai::SearchKind::Expectiminimax, true, 0.0, 1000000000.0, &apply_node_budget},
    {"time_budget_ms", ai::SearchKind::Expectiminimax, true, 0.0, 10000.0, &apply_time_budget_ms},
    {"playouts", ai::SearchKind::Mcts, true, 1.0, 1000000.0, &apply_playouts},
    {"leaf_search_depth", ai::SearchKind::Mcts, true, 0.0, 8.0, &apply_leaf_search_depth},
    {"exploration", ai::SearchKind::Mcts, false, 0.0, 10.0, &apply_exploration},
    {"max_nodes", ai::SearchKind::Graph, true, 1.0, 100000000.0, &apply_max_nodes},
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
    if (config.search != spec->kind) {
        error = "参数 " + std::string(key) + " 只适用于 " +
                std::string(ai::search_token(spec->kind)) + "，当前组合是 " +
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

// ===== 命令行 =====

/// @brief 命令行选项；默认值在这里唯一登记。
struct Options {
    ai::PlayerConfig a = *ai::level_preset(ai::kDefaultLevel);  ///< A 方组合
    ai::PlayerConfig b = *ai::level_preset(ai::kDefaultLevel);  ///< B 方组合
    std::string weights_a;                                      ///< A 方 n-tuple 权重路径
    std::string weights_b;                                      ///< B 方 n-tuple 权重路径
    std::vector<std::string> params_a;                          ///< A 方参数覆盖项
    std::vector<std::string> params_b;                          ///< B 方参数覆盖项
    int games = benchmark::kDefaultGames;                       ///< 总对局数
    std::uint32_t seed = benchmark::kDefaultSeed;               ///< 基准种子
    LayoutSource layouts_a;                                     ///< A 方布阵来源
    LayoutSource layouts_b;                                     ///< B 方布阵来源
    std::string start_from;                                     ///< 起始局面文件；空表示从空盘开
    int max_plies = benchmark::kDefaultMaxPlies;                ///< 单局手数上限
    std::string csv_path;                                       ///< 逐局 CSV 输出路径
    std::vector<std::string> report_paths;                      ///< 报告模式读入的 CSV
    bool help = false;                                          ///< 显示帮助
};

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

/// @brief 一方组合的可读描述，包含实际生效的搜索参数。
[[nodiscard]] std::string describe_player(const ai::PlayerConfig& config);

/// @brief 内置布阵数量的字符串，供帮助文本使用。
[[nodiscard]] std::string default_layout_count();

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

/// @brief 单次调用的规模上限：防止手误把 --games 写成天文数字后干跑一整夜。
constexpr int kMaxGames = 1'000'000;
constexpr int kMaxPlies = 10'000;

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
///         参数取的是选项里的文本而不是 `config.weights_path`，见 `#weights-silently-ignored`。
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

/// @brief 打印命令行说明；默认值取自 Options，避免与执行器配置分叉。
void print_usage(std::ostream& out) {
    const Options defaults;
    out << "用法: einstein_match [选项]\n"
        << "\n"
        << "  --a <" << level_tokens() << ">            A 方预设组合\n"
        << "  --b <" << level_tokens() << ">            B 方预设组合\n"
        << "  --search-a <" << search_choices() << ">     A 方搜索算法\n"
        << "  --search-b <" << search_choices() << ">     B 方搜索算法\n"
        << "  --eval-a <" << eval_choices() << ">       A 方叶节点评估\n"
        << "  --eval-b <" << eval_choices() << ">       B 方叶节点评估\n"
        << "  --weights-a <路径>              A 方 n-tuple 权重；省略用默认路径\n"
        << "  --weights-b <路径>              B 方 n-tuple 权重；省略用默认路径\n"
        << "  --param-a <键=值>               覆盖 A 方搜索参数，可重复\n"
        << "  --param-b <键=值>               覆盖 B 方搜索参数，可重复\n"
        << "                                 可用键: " << param_key_choices() << "\n"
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
        << "每局记录双方 layout id 与每手耗时；单步耗时只在 decide_move 前后计时。\n"
        << "同一配对组的两局共用骰序与 (A, B) 布阵，并交换红蓝；A 方在偶数局执红。\n";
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

/// @brief 解析命令行；失败时把原因写入 error 并返回空。
/// @note 切分与"缺少值/未知参数"的判定交给 `parse::Args`，取值是否合法仍由本工具决定。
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
    if (!ai::is_valid_player_config(options.a)) {
        error = "A 方组合非法：随机、贪婪与防守只能使用竞速表评估";
        return std::nullopt;
    }
    if (!ai::is_valid_player_config(options.b)) {
        error = "B 方组合非法：随机、贪婪与防守只能使用竞速表评估";
        return std::nullopt;
    }
    if (!check_weights(options.a, options.weights_a, "A", error) ||
        !check_weights(options.b, options.weights_b, "B", error)) {
        return std::nullopt;
    }
    return options;
}

/// @brief 一方组合的可读描述，包含实际生效的搜索参数。
[[nodiscard]] std::string describe_player(const ai::PlayerConfig& config) {
    std::ostringstream out;
    out << ai::search_token(config.search);
    switch (config.search) {
        case ai::SearchKind::Random:
            break;
        case ai::SearchKind::Expectiminimax:
            if (config.expectiminimax.node_budget > 0 || config.expectiminimax.time_budget_ms > 0) {
                out << "(id=" << config.expectiminimax.min_depth << ".."
                    << config.expectiminimax.max_depth;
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
    return out.str();
}

// ===== 统计 =====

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

/// @brief 分位数（最近秩法）；空样本返回 0。
[[nodiscard]] double percentile(std::vector<double> values, double p) {
    if (values.empty()) {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    const double rank = std::ceil(p / 100.0 * static_cast<double>(values.size()));
    std::size_t index = (rank >= 1.0) ? static_cast<std::size_t>(rank) - 1 : 0;
    if (index >= values.size()) {
        index = values.size() - 1;
    }
    return values[index];
}

/// @brief 一局对局的归一化结果，供汇总与报告共用。
struct Row {
    int group = 0;                ///< 配对组号（同组两局共享种子与布阵）
    std::uint32_t ai_seed = 0;    ///< 本组 AI 种子
    std::uint32_t dice_seed = 0;  ///< 本组骰子种子
    char a_side = 'r';            ///< A 方执色：'r' 红、'b' 蓝
    /// 布阵下标；从指定局面开局（`--start-from`）时没有布阵来源，两者为空。
    std::optional<std::size_t> layout_a_id;
    std::optional<std::size_t> layout_b_id;
    char winner = 'd';       ///< 'a'、'b'、'd'（和棋）
    bool aborted = false;    ///< 异常中断
    int plies = 0;           ///< 走子手数
    std::vector<double> ms;  ///< 每手决策耗时
};

/// @brief 一组布阵对的战绩。
struct PairTally {
    int games = 0;   ///< 对局数
    int a_wins = 0;  ///< A 胜
    int b_wins = 0;  ///< B 胜
    int draws = 0;   ///< 和棋
};

/// @brief 一个配对块的战绩；同组两局共享种子与布阵，块是配对推断的独立单元。
struct BlockTally {
    int games = 0;       ///< 有效对局数
    double score = 0.0;  ///< A 方得分（胜 1、和 0.5）
};

/// @brief 一批对局的汇总。
struct Summary {
    int games = 0;           ///< 总对局
    int errors = 0;          ///< 异常局
    int a_wins = 0;          ///< A 胜
    int b_wins = 0;          ///< B 胜
    int draws = 0;           ///< 和棋
    int plies = 0;           ///< 手数合计
    std::vector<double> ms;  ///< 全部单步耗时
    std::map<std::pair<std::optional<std::size_t>, std::optional<std::size_t>>, PairTally>
        pairs;  ///< 按布阵对分组；从指定局面开局时两者都为空
    /// 按 (AI 种子, 组号) 分块：各分片的组号都从 0 开始，只用组号会把不同分片并成一块，
    /// 见 `#pair-block-shard-key`。
    std::map<std::pair<std::uint32_t, int>, BlockTally> blocks;
};

/// @brief 把归一化结果累加进汇总。
void tally(Summary& summary, const Row& row) {
    ++summary.games;
    summary.plies += row.plies;
    summary.ms.insert(summary.ms.end(), row.ms.begin(), row.ms.end());
    PairTally& pair = summary.pairs[{row.layout_a_id, row.layout_b_id}];
    ++pair.games;
    if (row.aborted) {
        ++summary.errors;
        return;
    }
    BlockTally& block = summary.blocks[{row.ai_seed, row.group}];
    ++block.games;
    switch (row.winner) {
        case 'a':
            ++summary.a_wins;
            ++pair.a_wins;
            block.score += 1.0;
            break;
        case 'b':
            ++summary.b_wins;
            ++pair.b_wins;
            break;
        default:
            ++summary.draws;
            ++pair.draws;
            block.score += 0.5;
            break;
    }
}

/// @brief 块级得分率的聚类 bootstrap 区间：重采样完整配对块，而不是单局。
/// @note 同组两局共享骰序与布阵，按独立单局算区间会低估宽度。
[[nodiscard]] Interval block_score_interval(const std::vector<double>& rates) {
    if (rates.empty()) {
        return Interval{0.0, 0.0};
    }
    std::mt19937 rng(2026U);
    std::uniform_int_distribution<std::size_t> pick(0, rates.size() - 1);
    std::vector<double> means;
    means.reserve(10000);
    for (int i = 0; i < 10000; ++i) {
        double sum = 0.0;
        for (std::size_t k = 0; k < rates.size(); ++k) {
            sum += rates[pick(rng)];
        }
        means.push_back(sum / static_cast<double>(rates.size()));
    }
    std::sort(means.begin(), means.end());
    const auto quantile = [&means](double p) {
        const auto index = static_cast<std::size_t>(p * static_cast<double>(means.size()));
        return means[std::min(index, means.size() - 1)];
    };
    return Interval{quantile(0.025), quantile(0.975)};
}

/// @brief 一方的得分率（和棋记半分）；无对局返回 0。
[[nodiscard]] double score_rate(int wins, int draws, int games) noexcept {
    if (games <= 0) {
        return 0.0;
    }
    return 100.0 * (static_cast<double>(wins) + 0.5 * static_cast<double>(draws)) /
           static_cast<double>(games);
}

/// @brief 打印汇总；先打印自我描述的两行，再打印战绩、得分率与耗时分布。
/// @param players 形如 `A=... B=...` 的说明
/// @param setups 形如 `局数=... 种子=... 布阵A=... ...` 的说明
/// @param summary 汇总
void print_summary(const std::string& players, const std::string& setups, const Summary& summary) {
    std::cout << "# spec: " << players << " " << setups << "\n";
    std::cout << "对局=" << summary.games << ", 异常=" << summary.errors
              << ", A 胜=" << summary.a_wins << ", B 胜=" << summary.b_wins
              << ", 和=" << summary.draws << "\n";
    const int valid = summary.games - summary.errors;
    if (valid <= 0) {
        std::cout << "没有有效对局，无法计算胜率\n";
        return;
    }
    const Interval interval = wilson_interval(summary.a_wins, valid);
    std::cout << std::fixed << std::setprecision(2)
              << "A 胜率=" << 100.0 * static_cast<double>(summary.a_wins) / valid
              << "% (95% 置信区间 " << 100.0 * interval.low << "% ~ " << 100.0 * interval.high
              << "%), A 得分率=" << score_rate(summary.a_wins, summary.draws, valid)
              << "%, 平均手数=" << static_cast<double>(summary.plies) / valid << "\n";
    if (summary.blocks.size() > 1) {
        std::vector<double> rates;
        rates.reserve(summary.blocks.size());
        int block_games = 0;
        for (const auto& entry : summary.blocks) {
            if (entry.second.games > 0) {
                rates.push_back(entry.second.score / static_cast<double>(entry.second.games));
                block_games += entry.second.games;
            }
        }
        if (!rates.empty()) {
            double sum = 0.0;
            for (const double rate : rates) {
                sum += rate;
            }
            const double mean = sum / static_cast<double>(rates.size());
            const Interval block_interval = block_score_interval(rates);
            std::cout << "配对块: " << rates.size() << " 块（有效局 " << block_games
                      << "），块级 A 得分率=" << 100.0 * mean << "% (聚类 bootstrap 95% CI "
                      << 100.0 * block_interval.low << "% ~ " << 100.0 * block_interval.high
                      << "%)\n";
        }
    }
    if (!summary.ms.empty()) {
        std::cout << "每手耗时 ms: n=" << summary.ms.size()
                  << " p50=" << percentile(summary.ms, 50.0)
                  << " p95=" << percentile(summary.ms, 95.0)
                  << " p99=" << percentile(summary.ms, 99.0)
                  << " max=" << percentile(summary.ms, 100.0) << "\n";
    }
    if (summary.pairs.size() > 1) {
        std::vector<
            std::pair<std::pair<std::optional<std::size_t>, std::optional<std::size_t>>, PairTally>>
            sorted(summary.pairs.begin(), summary.pairs.end());
        std::sort(sorted.begin(), sorted.end(), [](const auto& lhs, const auto& rhs) {
            return score_rate(lhs.second.a_wins, lhs.second.draws, lhs.second.games) >
                   score_rate(rhs.second.a_wins, rhs.second.draws, rhs.second.games);
        });
        std::cout << "\n布阵对: " << summary.pairs.size() << " 组（按 A 得分率降序）\n";
        std::cout << "  layout_a_id layout_b_id 局数 A 得分率 A 胜率(95% 置信区间)\n";
        const auto id_column = [](std::optional<std::size_t> id) {
            return id.has_value() ? std::to_string(*id) : std::string("-");
        };
        for (const auto& [key, tally_view] : sorted) {
            const Interval pair_interval = wilson_interval(tally_view.a_wins, tally_view.games);
            const double pair_win = 100.0 * static_cast<double>(tally_view.a_wins) /
                                    static_cast<double>(tally_view.games);
            std::cout << std::setw(12) << id_column(key.first) << std::setw(12)
                      << id_column(key.second) << std::setw(5) << tally_view.games << std::setw(10)
                      << score_rate(tally_view.a_wins, tally_view.draws, tally_view.games) << "%  "
                      << pair_win << "% (" << 100.0 * pair_interval.low << "~"
                      << 100.0 * pair_interval.high << ")\n";
        }
    }
}

// ===== CSV =====

/// @brief 把逐局记录写成 CSV；打开或写入失败时抛出 runtime_error。
/// @note 同时写 layout id 与布阵字面值：id 依赖来源顺序，字面值让 CSV 自解释，
///       即使两个分片用了不同来源也能看懂。
void write_csv(const std::string& path, const std::string& spec, const std::vector<Row>& rows,
               const Layouts& layouts_a, const Layouts& layouts_b) {
    std::ofstream out(path);
    if (!out) {
        throw std::runtime_error("无法写入 CSV 文件: " + path);
    }
    out << "# spec: " << spec << "\n";
    out << "game,group,ai_seed,dice_seed,a_side,layout_a_id,layout_a,layout_b_id,layout_b,winner,"
           "plies,aborted,ms_moves\n";
    out << std::fixed << std::setprecision(3);
    // 从指定局面开局时没有布阵来源，四列一律留空；报告读入时把空字段还原成空值。
    const auto id_text = [](std::optional<std::size_t> id) {
        return id.has_value() ? std::to_string(*id) : std::string();
    };
    const auto layout_field = [](const Layouts& layouts, std::optional<std::size_t> id) {
        return id.has_value() ? layout_text(layouts[*id]) : std::string();
    };
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const Row& row = rows[i];
        out << i << ',' << row.group << ',' << row.ai_seed << ',' << row.dice_seed << ','
            << row.a_side << ',' << id_text(row.layout_a_id) << ','
            << layout_field(layouts_a, row.layout_a_id) << ',' << id_text(row.layout_b_id) << ','
            << layout_field(layouts_b, row.layout_b_id) << ',' << row.winner << ',' << row.plies
            << ',' << (row.aborted ? 1 : 0) << ",\"";
        for (std::size_t k = 0; k < row.ms.size(); ++k) {
            if (k != 0) {
                out << ' ';
            }
            out << row.ms[k];
        }
        out << "\"\n";
    }
    if (!out) {
        throw std::runtime_error("写入 CSV 失败: " + path);
    }
}

/// @brief 解析一行 `winner` 字段。
[[nodiscard]] char parse_winner(std::string_view text) {
    if (text == "a") {
        return 'a';
    }
    if (text == "b") {
        return 'b';
    }
    return 'd';
}

/// @brief 读入一个 CSV；格式不符时抛出 runtime_error。
[[nodiscard]] std::vector<Row> read_csv(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("无法读取 CSV 文件: " + path);
    }
    std::vector<Row> rows;
    std::string line;
    int line_number = 0;
    while (std::getline(in, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || (line.size() >= 7 && line.compare(0, 7, "# spec:") == 0)) {
            continue;
        }
        if (line.rfind("game,", 0) == 0) {
            continue;  // 表头
        }
        std::vector<std::string> fields;
        std::string field;
        bool quoted = false;
        for (const char ch : line) {
            if (ch == '"') {
                quoted = !quoted;
            } else if (ch == ',' && !quoted) {
                fields.push_back(field);
                field.clear();
            } else {
                field.push_back(ch);
            }
        }
        fields.push_back(field);
        if (fields.size() != 13) {
            throw std::runtime_error("CSV 第 " + std::to_string(line_number) +
                                     " 行字段数不是 13（旧格式请用新版本重新生成）");
        }
        Row row;
        const auto ai_seed = parse::uint32(fields[2]);
        const auto dice_seed = parse::uint32(fields[3]);
        if (!ai_seed || !dice_seed) {
            throw std::runtime_error("CSV 第 " + std::to_string(line_number) +
                                     " 行种子列不是十进制整数（旧格式请用新版本重新生成）");
        }
        // 逐字段严格解析：失败时报出列名与行号，不做会抛异常的隐式转换。
        const auto parse_int_field = [&](std::size_t index, const char* name) {
            const std::string& text = fields[index];
            int value = 0;
            const char* const end = text.data() + text.size();
            const auto [ptr, error] = std::from_chars(text.data(), end, value);
            if (error != std::errc{} || ptr != end) {
                throw std::runtime_error("CSV 第 " + std::to_string(line_number) + " 行的" + name +
                                         "不是整数: \"" + text + "\"");
            }
            return value;
        };
        const auto parse_layout_id = [&](std::size_t index,
                                         const char* name) -> std::optional<std::size_t> {
            if (fields[index].empty()) {
                return std::nullopt;
            }
            const int value = parse_int_field(index, name);
            if (value < 0) {
                throw std::runtime_error("CSV 第 " + std::to_string(line_number) + " 行的" + name +
                                         "不能为负");
            }
            return static_cast<std::size_t>(value);
        };
        row.group = parse_int_field(1, "组号");
        row.ai_seed = *ai_seed;
        row.dice_seed = *dice_seed;
        row.a_side = fields[4].empty() ? 'r' : fields[4][0];
        row.layout_a_id = parse_layout_id(5, "布阵 A id");
        row.layout_b_id = parse_layout_id(7, "布阵 B id");
        row.winner = parse_winner(fields[9]);
        row.plies = parse_int_field(10, "手数");
        row.aborted = (fields[11] == "1");
        std::istringstream ms_stream(fields[12]);
        double value = 0.0;
        while (ms_stream >> value) {
            row.ms.push_back(value);
        }
        rows.push_back(std::move(row));
    }
    if (rows.empty()) {
        throw std::runtime_error("CSV 没有对局记录: " + path);
    }
    return rows;
}

// ===== 主流程 =====

/// @brief 内置布阵数量的字符串，供帮助文本使用。
[[nodiscard]] std::string default_layout_count() {
    return std::to_string(benchmark::kDefaultLayouts.size());
}

/// @brief 把种子格式化成十进制文本；与 `--seed` 的输入格式保持一致。
[[nodiscard]] std::string seed_text(std::uint32_t seed) {
    return std::to_string(seed);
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
        // 报告模式：只读 CSV，合并后重算汇总，不跑对局。
        if (!parsed->report_paths.empty()) {
            Summary summary;
            for (const std::string& path : parsed->report_paths) {
                for (const Row& row : read_csv(path)) {
                    tally(summary, row);
                }
            }
            const std::string setups =
                "来源=" + std::to_string(parsed->report_paths.size()) + " 个 CSV";
            print_summary("报告模式", setups, summary);
            return summary.errors == 0 ? 0 : 1;
        }

        benchmark::MatchConfig config;
        config.a = parsed->a;
        config.b = parsed->b;
        config.a.weights_path =
            parsed->weights_a.empty() ? std::string_view{} : std::string_view(parsed->weights_a);
        config.b.weights_path =
            parsed->weights_b.empty() ? std::string_view{} : std::string_view(parsed->weights_b);
        config.games = parsed->games;
        config.ai_seed = parsed->seed;
        config.dice_seed = parsed->seed;
        config.max_plies = parsed->max_plies;
        config.paired = true;
        config.seed_policy = benchmark::SeedPolicy::PerGame;
        if (parsed->start_from.empty()) {
            if (!load_layouts(parsed->layouts_a, config.ai_seed, config.layouts_a, error) ||
                !load_layouts(parsed->layouts_b, config.ai_seed, config.layouts_b, error)) {
                std::cerr << "参数错误: " << error << "\n";
                return 2;
            }
        } else if (!benchmark::load_starts(parsed->start_from, config.starts, error)) {
            std::cerr << "参数错误: " << error << "\n";
            return 2;
        }

        const benchmark::MatchResult result = benchmark::run_match(config);

        Summary summary;
        std::vector<Row> rows;
        rows.reserve(result.games.size());
        for (const benchmark::GameRecord& game : result.games) {
            Row row;
            row.group = game.group;
            row.ai_seed = game.ai_seed;
            row.dice_seed = game.dice_seed;
            row.a_side = game.a_side == core::Side::Red ? 'r' : 'b';
            row.layout_a_id = game.layout_a_index;
            row.layout_b_id = game.layout_b_index;
            row.aborted = game.aborted;
            row.plies = game.plies;
            row.ms = game.move_ms;
            if (!game.aborted && game.winner == game.a_side) {
                row.winner = 'a';
            } else if (!game.aborted && game.winner != core::Side::None) {
                row.winner = 'b';
            }
            tally(summary, row);
            rows.push_back(std::move(row));
        }

        const std::string players =
            "A=" + describe_player(config.a) + " B=" + describe_player(config.b);
        std::ostringstream setups;
        setups << "局数=" << config.games << " 种子=" << seed_text(config.ai_seed)
               << " 布阵A=" << describe_layout_source(parsed->layouts_a)
               << " 布阵B=" << describe_layout_source(parsed->layouts_b)
               << " 手数上限=" << config.max_plies << " 配对=是 播种=每局";
        if (!config.starts.empty()) {
            setups << " 起点=" << config.starts.size() << " 个局面";
        }
        print_summary(players, setups.str(), summary);
        std::cout << std::fixed << std::setprecision(2) << "总耗时=" << result.elapsed_ms / 1000.0
                  << " s\n";

        if (!parsed->csv_path.empty()) {
            std::ostringstream spec;
            spec << "a=" << describe_player(config.a) << " b=" << describe_player(config.b)
                 << " games=" << config.games << " seed=" << seed_text(config.ai_seed)
                 << " layouts_a=" << describe_layout_source(parsed->layouts_a)
                 << " layouts_b=" << describe_layout_source(parsed->layouts_b)
                 << " max_plies=" << config.max_plies << " paired=on";
            if (!config.starts.empty()) {
                spec << " starts=" << config.starts.size();
            }
            write_csv(parsed->csv_path, spec.str(), rows, config.layouts_a, config.layouts_b);
        }
        return result.errors == 0 ? 0 : 1;
    } catch (const std::exception& exception) {
        std::cerr << "匹配失败: " << exception.what() << "\n";
        return 1;
    }
}
