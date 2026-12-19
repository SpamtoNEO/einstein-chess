/// @file benchmarks/match_report.cpp
/// @brief 配对赛的逐局记录、统计与 CSV 读写。

#include "match_report.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "ai/fnv1a.h"
#include "ai/ntuple.h"
#include "match_text.h"
#include "parse/integer.h"
#include "start_position.h"

namespace benchmark {
namespace {

constexpr std::string_view kSpecPrefix = "# spec: ";

// 双侧 95% Wilson 区间使用的标准正态分位数。
constexpr double kZ95 = 1.96;

[[nodiscard]] std::string layout_text(const core::Board::Layout& layout) {
    std::ostringstream out;
    for (std::size_t i = 0; i < layout.size(); ++i) {
        if (i != 0) {
            out << '-';
        }
        out << layout[i];
    }
    return out.str();
}

// 统计

// 二项比例的 Wilson 95% 置信区间。
struct Interval {
    double low = 0.0;   ///< 下界
    double high = 0.0;  ///< 上界
};

[[nodiscard]] Interval wilson_interval(int successes, int trials) noexcept {
    if (trials <= 0) {
        return {};
    }
    const auto n = static_cast<double>(trials);
    const double p = static_cast<double>(successes) / n;
    const double z2 = kZ95 * kZ95;
    const double denominator = 1.0 + z2 / n;
    const double center = (p + z2 / (2.0 * n)) / denominator;
    const double margin = kZ95 * std::sqrt(p * (1.0 - p) / n + z2 / (4.0 * n * n)) / denominator;
    return {std::max(0.0, center - margin), std::min(1.0, center + margin)};
}

// 输入已排序，按最近秩法取分位数。
[[nodiscard]] double percentile(const std::vector<double>& values, double p) {
    if (values.empty()) {
        return 0.0;
    }
    const double rank = std::ceil(p / 100.0 * static_cast<double>(values.size()));
    std::size_t index = (rank >= 1.0) ? static_cast<std::size_t>(rank) - 1 : 0;
    if (index >= values.size()) {
        index = values.size() - 1;
    }
    return values[index];
}

using LayoutPair = std::pair<std::string, std::string>;

// 现场比赛与 CSV 重算都按同一套逐局记录汇总。
struct Row {
    int group = 0;                ///< 配对组号（同组两局共享种子与布阵）
    std::uint32_t ai_seed = 0;    ///< 本组 AI 种子
    std::uint32_t dice_seed = 0;  ///< 本组骰子种子
    char a_side = 'r';            ///< A 方执色：'r' 红、'b' 蓝
    // 使用指定起点时，两方都没有布阵下标。
    std::optional<std::size_t> layout_a_id;
    std::optional<std::size_t> layout_b_id;
    LayoutPair layouts;      ///< 实际排列，跨分片分组时不能依赖局部下标
    char winner = 'd';       ///< 'a'、'b'、'd'（和棋）
    bool aborted = false;    ///< 异常中断
    int plies = 0;           ///< 走子手数
    std::vector<double> ms;  ///< 每手决策耗时
};

struct PairTally {
    int games = 0;   ///< 对局数
    int a_wins = 0;  ///< A 胜
    int b_wins = 0;  ///< B 胜
    int draws = 0;   ///< 和棋
};

struct Summary {
    int games = 0;           ///< 总对局
    int errors = 0;          ///< 异常局
    int a_wins = 0;          ///< A 胜
    int b_wins = 0;          ///< B 胜
    int draws = 0;           ///< 和棋
    std::vector<double> ms;  ///< 每个有效走子恰有一个样本，样本数也就是有效总手数
    std::map<LayoutPair, PairTally> pairs;
    std::vector<double> block_rates;  ///< 每个完整配对中 A 的得分率
};

// 单局指标统计所有正常结束的对局，配对指标只使用双方都完成的组。
void tally_pair(Summary& summary, const Row& red, const Row& blue) {
    double score = 0.0;
    for (const auto* row : {&red, &blue}) {
        ++summary.games;
        if (row->aborted) {
            ++summary.errors;
            continue;
        }
        summary.ms.insert(summary.ms.end(), row->ms.begin(), row->ms.end());
        auto& pair = summary.pairs[row->layouts];
        ++pair.games;
        if (row->winner == 'a') {
            ++summary.a_wins;
            ++pair.a_wins;
            score += 1.0;
        } else if (row->winner == 'b') {
            ++summary.b_wins;
            ++pair.b_wins;
        } else {
            ++summary.draws;
            ++pair.draws;
            score += 0.5;
        }
    }
    if (!red.aborted && !blue.aborted) {
        summary.block_rates.push_back(score / 2.0);
    }
}

// 同组两局共享骰序，不能当成两次独立观测。bootstrap 每次重抽完整的一组。
[[nodiscard]] Interval block_score_interval(const std::vector<double>& rates) {
    if (rates.empty()) {
        return Interval{0.0, 0.0};
    }
    std::mt19937 rng(2026U);
    std::uniform_int_distribution<std::size_t> pick(0, rates.size() - 1);
    std::vector<double> means;
    constexpr int kResamples = 10'000;
    means.reserve(kResamples);
    for (int i = 0; i < kResamples; ++i) {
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

// 一方的得分率（和棋记半分）；无对局返回 0。
[[nodiscard]] double score_rate(int wins, int draws, int games) noexcept {
    if (games <= 0) {
        return 0.0;
    }
    return 100.0 * (static_cast<double>(wins) + 0.5 * static_cast<double>(draws)) /
           static_cast<double>(games);
}

void print_summary(const std::string& players, const std::string& setups, Summary& summary) {
    std::cout << kSpecPrefix << players << " " << setups << "\n";
    std::cout << "对局=" << summary.games << ", 异常=" << summary.errors
              << ", A 胜=" << summary.a_wins << ", B 胜=" << summary.b_wins
              << ", 和=" << summary.draws << "\n";
    const int valid = summary.games - summary.errors;
    if (valid <= 0) {
        std::cout << "没有有效对局，无法计算胜率\n";
        return;
    }
    const auto interval = wilson_interval(summary.a_wins, valid);
    std::cout << std::fixed << std::setprecision(2)
              << "A 胜率=" << 100.0 * static_cast<double>(summary.a_wins) / valid
              << "% (95% 置信区间 " << 100.0 * interval.low << "% ~ " << 100.0 * interval.high
              << "%), A 得分率=" << score_rate(summary.a_wins, summary.draws, valid)
              << "%, 平均手数=" << static_cast<double>(summary.ms.size()) / valid << "\n";
    const auto& rates = summary.block_rates;
    std::cout << "配对块: " << rates.size() << " 块（有效局 " << rates.size() * 2 << "）";
    if (rates.size() >= 2) {
        const double mean =
            std::accumulate(rates.begin(), rates.end(), 0.0) / static_cast<double>(rates.size());
        const auto block_interval = block_score_interval(rates);
        std::cout << "，块级 A 得分率=" << 100.0 * mean << "% (聚类 bootstrap 95% CI "
                  << 100.0 * block_interval.low << "% ~ " << 100.0 * block_interval.high << "%)";
    }
    std::cout << "\n";
    if (!summary.ms.empty()) {
        std::sort(summary.ms.begin(), summary.ms.end());
        std::cout << "每手耗时 ms: n=" << summary.ms.size()
                  << " p50=" << percentile(summary.ms, 50.0)
                  << " p95=" << percentile(summary.ms, 95.0)
                  << " p99=" << percentile(summary.ms, 99.0) << " max=" << summary.ms.back()
                  << "\n";
    }
    if (summary.pairs.size() > 1) {
        std::vector<std::pair<LayoutPair, PairTally>> sorted(summary.pairs.begin(),
                                                             summary.pairs.end());
        std::sort(sorted.begin(), sorted.end(), [](const auto& lhs, const auto& rhs) {
            return score_rate(lhs.second.a_wins, lhs.second.draws, lhs.second.games) >
                   score_rate(rhs.second.a_wins, rhs.second.draws, rhs.second.games);
        });
        std::cout << "\n布阵对: " << summary.pairs.size() << " 组（按 A 得分率降序）\n";
        std::cout << "     layout_a    layout_b 局数 A 得分率 A 胜率(95% 置信区间)\n";
        for (const auto& [key, tally_view] : sorted) {
            const auto pair_interval = wilson_interval(tally_view.a_wins, tally_view.games);
            const double pair_win = 100.0 * static_cast<double>(tally_view.a_wins) /
                                    static_cast<double>(tally_view.games);
            std::cout << std::setw(12) << key.first << std::setw(12) << key.second << std::setw(5)
                      << tally_view.games << std::setw(10)
                      << score_rate(tally_view.a_wins, tally_view.draws, tally_view.games) << "%  "
                      << pair_win << "% (" << 100.0 * pair_interval.low << "~"
                      << 100.0 * pair_interval.high << ")\n";
        }
    }
}

// CSV 读写

constexpr std::string_view kCsvHeader =
    "game,group,ai_seed,dice_seed,a_side,layout_a_id,layout_a,layout_b_id,layout_b,winner,"
    "plies,aborted,ms_moves";

// 下标只在当前布阵来源中有效。额外写入实际排列，便于跨分片分组。
void write_csv(const std::string& path, const std::string& spec, const std::vector<Row>& rows) {
    // 开赛时检查过的路径可能已被另一场比赛占用。C++17 用 wx 在创建时拒绝覆盖。
    std::FILE* file = nullptr;
#ifdef _WIN32
    _wfopen_s(&file, std::filesystem::u8path(path).c_str(), L"wx");
#else
    file = std::fopen(path.c_str(), "wx");
#endif
    if (!file) {
        throw std::runtime_error("无法新建 CSV 文件，请检查路径是否已占用: " + path);
    }
    std::unique_ptr<std::FILE, decltype(&std::fclose)> output(file, &std::fclose);
    std::ostringstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    const auto write_lines = [&] {
        const auto text = out.str();
        if (std::fwrite(text.data(), 1, text.size(), output.get()) != text.size()) {
            throw std::runtime_error("写入 CSV 失败: " + path);
        }
        out.str({});
    };
    out << kSpecPrefix << spec << "\n";
    out << kCsvHeader << "\n";
    write_lines();
    out << std::fixed << std::setprecision(3);
    // 指定起始局面时，两方的布阵下标和实际排列共四列留空。
    const auto id_text = [](std::optional<std::size_t> id) {
        return id.has_value() ? std::to_string(*id) : std::string();
    };
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        out << i << ',' << row.group << ',' << row.ai_seed << ',' << row.dice_seed << ','
            << row.a_side << ',' << id_text(row.layout_a_id) << ',' << row.layouts.first << ','
            << id_text(row.layout_b_id) << ',' << row.layouts.second << ',' << row.winner << ','
            << row.plies << ',' << (row.aborted ? 1 : 0) << ",\"";
        for (std::size_t k = 0; k < row.ms.size(); ++k) {
            if (k != 0) {
                out << ' ';
            }
            out << row.ms[k];
        }
        out << "\"\n";
        write_lines();
    }
    if (std::fclose(output.release()) != 0) {
        throw std::runtime_error("写入 CSV 失败: " + path);
    }
}

// 按实际权重内容区分配置，文件改名不影响比较。
std::string player_spec(const ai::PlayerConfig& config) {
    std::string description = describe_player(config);
    if (config.eval == ai::EvalKind::Ntuple) {
        const auto path = config.weights_path.empty() ? ai::detail::default_ntuple_weights_path()
                                                      : std::string(config.weights_path);
        const auto& weights = ai::detail::cached_ntuple_weights(path).weights();
        const auto hash = ai::detail::fnv1a64(weights.data(), weights.size() * sizeof(float));
        description += "@" + std::to_string(hash);
    }
    return description;
}

// 配对赛参数中影响合并的部分。不同分片可以各自选择布阵来源。
struct CsvSpec {
    std::string players;
    int games = 0;
    std::uint32_t ai_seed = 0;
    std::uint32_t dice_seed = 0;
    int max_plies = 0;
    LayoutSource layouts_a;
    LayoutSource layouts_b;
    std::string starts;
};

// 按固定顺序读取本工具写出的配置行，文件路径允许包含空格。
CsvSpec parse_spec(const std::string& line) {
    if (line.rfind(kSpecPrefix, 0) != 0) {
        throw std::runtime_error("缺少 # spec 配置行");
    }
    std::istringstream input(line.substr(kSpecPrefix.size()));
    const auto field = [&](const std::string& key) {
        std::string name;
        std::string value;
        if (!std::getline(input >> std::ws, name, '=') || name != key ||
            !(input >> std::quoted(value)) || value.empty()) {
            throw std::runtime_error("配置字段无效: " + key);
        }
        return value;
    };
    CsvSpec spec;
    const auto a = field("a");
    const auto b = field("b");
    if ((a.find("+ntuple") != std::string::npos && a.find('@') == std::string::npos) ||
        (b.find("+ntuple") != std::string::npos && b.find('@') == std::string::npos)) {
        throw std::runtime_error("配置缺少权重摘要，请重新生成 CSV");
    }
    spec.players = "A=" + a + " B=" + b;
    const auto games = parse::uint32(field("games"));
    const auto ai_seed = parse::uint32(field("seed"));
    // 命令行共用一个种子。只有分别播种的比赛才在 layouts_a 前多写一个 dice_seed。
    const auto dice_seed =
        (input >> std::ws).peek() == 'd' ? parse::uint32(field("dice_seed")) : ai_seed;
    const auto layouts_a = field("layouts_a");
    const auto layouts_b = field("layouts_b");
    const auto limit = parse::uint32(field("max_plies"));
    if (!games || *games == 0 || *games > kMaxGames || *games % 2 != 0 || !ai_seed || !dice_seed ||
        !limit || *limit == 0 || *limit > kMaxPlies || field("paired") != "on") {
        throw std::runtime_error("局数、种子、手数上限或配对方式无效");
    }
    spec.games = static_cast<int>(*games);
    spec.ai_seed = *ai_seed;
    spec.dice_seed = *dice_seed;
    spec.max_plies = static_cast<int>(*limit);
    if (input >> std::ws && !input.eof()) {
        spec.starts = field("starts");
        if (spec.starts.find('@') == std::string::npos) {
            throw std::runtime_error("配置缺少起点摘要，请重新生成 CSV");
        }
        if (!(input >> std::ws).eof()) {
            throw std::runtime_error("配置行有多余字段");
        }
    }
    if (spec.starts.empty()) {
        std::string error;
        if (!parse_layout_source(layouts_a, spec.layouts_a, error) ||
            !parse_layout_source(layouts_b, spec.layouts_b, error)) {
            throw std::runtime_error("布阵来源无效: " + error);
        }
    } else if (layouts_a != "-" || layouts_b != "-") {
        throw std::runtime_error("指定起点时不能同时声明布阵来源");
    }
    return spec;
}

// 只解析本工具生成的 CSV。仅末列带引号，各字段都不含逗号。
Row parse_row(const std::string& line, const CsvSpec& spec, int index) {
    std::array<std::string, 13> fields;
    std::istringstream input(line);
    for (auto& field : fields) {
        if (!std::getline(input, field, ',')) {
            throw std::runtime_error("CSV 字段不完整");
        }
    }
    if (!input.eof()) {
        throw std::runtime_error("CSV 有多余字段");
    }

    Row row;
    row.group = index / 2;
    row.ai_seed = spec.ai_seed + static_cast<std::uint32_t>(row.group);
    row.dice_seed = spec.dice_seed + static_cast<std::uint32_t>(row.group);
    row.a_side = index % 2 == 0 ? 'r' : 'b';
    if (fields[0] != std::to_string(index) || fields[1] != std::to_string(row.group) ||
        parse::uint32(fields[2]) != row.ai_seed || parse::uint32(fields[3]) != row.dice_seed ||
        fields[4] != std::string(1, row.a_side)) {
        throw std::runtime_error("局号、组号、种子或执色不符合配对顺序");
    }
    if (spec.starts.empty()) {
        const auto parse_layout = [&](std::size_t col, const LayoutSource& source) {
            const auto id = parse::uint32(fields[col]);
            core::Board::Layout layout{};
            if (!id || !parse_layout_text(fields[col + 1], layout)) {
                throw std::runtime_error("布阵编号或排列无效");
            }
            // 外部文件可能已移走，离线汇总只使用分片自身能确定的约束。
            if (source.kind != LayoutKind::File) {
                const auto count = source.kind == LayoutKind::All
                                       ? kAllLayouts
                                       : static_cast<std::size_t>(source.count);
                if (*id != static_cast<std::size_t>(row.group) % count) {
                    throw std::runtime_error("布阵编号不符合分组轮换顺序");
                }
                if (source.kind == LayoutKind::Builtin && layout != kDefaultLayouts[*id]) {
                    throw std::runtime_error("布阵排列与内置编号不符");
                }
            }
            return std::make_pair(*id, layout_text(layout));
        };
        std::tie(row.layout_a_id, row.layouts.first) = parse_layout(5, spec.layouts_a);
        std::tie(row.layout_b_id, row.layouts.second) = parse_layout(7, spec.layouts_b);
    } else if (!fields[5].empty() || !fields[6].empty() || !fields[7].empty() ||
               !fields[8].empty()) {
        throw std::runtime_error("指定起点时布阵列应为空");
    }
    if (fields[11] != "0" && fields[11] != "1") {
        throw std::runtime_error("aborted 必须为 0 或 1");
    }
    row.aborted = fields[11] == "1";
    if (fields[9] != "a" && fields[9] != "b" && fields[9] != "d") {
        throw std::runtime_error("winner 必须为 a、b 或 d");
    }
    row.winner = fields[9][0];
    const auto plies = parse::uint32(fields[10]);
    if (!plies || *plies > static_cast<unsigned>(spec.max_plies) ||
        (row.aborted && row.winner != 'd') || (!row.aborted && *plies == 0) ||
        (!row.aborted && row.winner == 'd' && *plies != static_cast<unsigned>(spec.max_plies))) {
        throw std::runtime_error("手数与胜负、异常标记或手数上限不符");
    }
    row.plies = static_cast<int>(*plies);
    // 普通开局红先，决胜一手由胜方走出。指定起点可能是蓝方先行。
    if (spec.starts.empty() && !row.aborted && row.winner != 'd') {
        const char last_side = row.plies % 2 == 1 ? 'r' : 'b';
        if ((row.winner == 'a') != (last_side == row.a_side)) {
            throw std::runtime_error("胜方与最后一手的行棋方不符");
        }
    }
    const auto& times = fields[12];
    if (times.size() < 2 || times.front() != '"' || times.back() != '"') {
        throw std::runtime_error("ms_moves 缺少引号");
    }
    std::istringstream moves(times.substr(1, times.size() - 2));
    std::string token;
    while (moves >> token) {
        double ms = 0.0;
        const auto end = token.data() + token.size();
        const auto result = std::from_chars(token.data(), end, ms);
        if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(ms) || ms < 0) {
            throw std::runtime_error("ms_moves 含无效耗时");
        }
        row.ms.push_back(ms);
    }
    if (row.ms.size() != *plies) {
        throw std::runtime_error("ms_moves 数量与手数不符");
    }
    return row;
}

}  // namespace

bool report_csv(const std::vector<std::string>& paths) {
    Summary summary;
    std::optional<CsvSpec> first;
    std::set<std::uint32_t> ai_seeds;
    std::set<std::uint32_t> dice_seeds;
    for (const auto& path : paths) {
        std::ifstream input(std::filesystem::u8path(path));
        if (!input) {
            throw std::runtime_error("无法读取 CSV 文件: " + path);
        }
        std::size_t line_number = 0;
        const auto next_line = [&]() {
            std::string line;
            if (!read_match_line(input, line, line_number)) {
                throw std::runtime_error("CSV 未读完，文件可能被截断");
            }
            return line;
        };
        try {
            const auto spec = parse_spec(next_line());
            if (spec.games > std::numeric_limits<int>::max() - summary.games) {
                throw std::runtime_error("分片累计局数过大");
            }
            if (!first) {
                first = spec;
            } else if (first->players != spec.players || first->max_plies != spec.max_plies ||
                       first->starts != spec.starts) {
                throw std::runtime_error("分片的 AI 配置、手数上限或起点不一致");
            }
            if (next_line() != kCsvHeader) {
                throw std::runtime_error("CSV 表头不匹配");
            }
            for (int i = 0; i < spec.games; i += 2) {
                const auto red = parse_row(next_line(), spec, i);
                if (!ai_seeds.insert(red.ai_seed).second) {
                    throw std::runtime_error("AI 种子重复: " + std::to_string(red.ai_seed));
                }
                if (!dice_seeds.insert(red.dice_seed).second) {
                    throw std::runtime_error("骰子种子重复: " + std::to_string(red.dice_seed));
                }
                const auto blue = parse_row(next_line(), spec, i + 1);
                if (red.layouts != blue.layouts || red.layout_a_id != blue.layout_a_id ||
                    red.layout_b_id != blue.layout_b_id) {
                    throw std::runtime_error("同组两局的布阵不一致");
                }
                tally_pair(summary, red, blue);
            }
            if (input.peek() != std::char_traits<char>::eof() || input.bad()) {
                ++line_number;
                throw std::runtime_error("CSV 有多余记录或读取出错");
            }
        } catch (const std::runtime_error& error) {
            throw std::runtime_error(path + " 第 " + std::to_string(line_number) +
                                     " 行: " + error.what());
        }
    }
    if (!first) {
        throw std::runtime_error("缺少 CSV 文件");
    }
    print_summary("报告模式 " + first->players, "来源=" + std::to_string(paths.size()) + " 个 CSV",
                  summary);
    return summary.errors == 0;
}

void report_match(const Options& options, const MatchConfig& config, const MatchResult& result) {
    Summary summary;
    std::vector<Row> rows;
    rows.reserve(result.games.size());
    for (const auto& game : result.games) {
        Row row;
        row.group = game.group;
        row.ai_seed = game.ai_seed;
        row.dice_seed = game.dice_seed;
        row.a_side = game.a_side == core::Side::Red ? 'r' : 'b';
        row.layout_a_id = game.layout_a_index;
        row.layout_b_id = game.layout_b_index;
        if (row.layout_a_id && row.layout_b_id) {
            row.layouts = {layout_text(config.layouts_a[*row.layout_a_id]),
                           layout_text(config.layouts_b[*row.layout_b_id])};
        }
        row.aborted = game.aborted;
        row.plies = game.plies;
        row.ms = game.move_ms;
        if (!game.aborted && game.winner == game.a_side) {
            row.winner = 'a';
        } else if (!game.aborted && game.winner != core::Side::None) {
            row.winner = 'b';
        }
        rows.push_back(std::move(row));
        if (rows.size() % 2 == 0) {
            tally_pair(summary, rows[rows.size() - 2], rows.back());
        }
    }

    const auto a = player_spec(config.a);
    const auto b = player_spec(config.b);
    const std::string players = "A=" + a + " B=" + b;
    const auto layouts_a = config.starts.empty() ? describe_layout_source(options.layouts_a) : "-";
    const auto layouts_b = config.starts.empty() ? describe_layout_source(options.layouts_b) : "-";
    std::ostringstream setups;
    setups << "局数=" << config.games << " 种子=" << config.ai_seed;
    if (config.dice_seed != config.ai_seed) {
        setups << " 骰子种子=" << config.dice_seed;
    }
    setups << " 布阵A=" << layouts_a << " 布阵B=" << layouts_b << " 手数上限=" << config.max_plies
           << " 配对=是 播种=每局";
    if (!config.starts.empty()) {
        setups << " 起点=" << config.starts.size() << " 个局面";
    }
    print_summary(players, setups.str(), summary);
    std::cout << std::fixed << std::setprecision(2) << "总耗时=" << result.elapsed_ms / 1000.0
              << " s\n";

    if (!options.csv_path.empty()) {
        std::ostringstream spec;
        spec << "a=" << a << " b=" << b << " games=" << config.games << " seed=" << config.ai_seed;
        if (config.dice_seed != config.ai_seed) {
            spec << " dice_seed=" << config.dice_seed;
        }
        spec << " layouts_a=" << std::quoted(layouts_a) << " layouts_b=" << std::quoted(layouts_b)
             << " max_plies=" << config.max_plies << " paired=on";
        if (!config.starts.empty()) {
            ai::detail::Fnv1a64 hash;
            for (const auto& state : config.starts) {
                const std::string text = format_start(state);
                hash.update(text.data(), text.size());
            }
            spec << " starts=" << config.starts.size() << '@' << hash.value();
        }
        write_csv(options.csv_path, spec.str(), rows);
    }
}

}  // namespace benchmark
