/// @file benchmarks/match_report.cpp
/// @brief 配对赛的逐局记录、统计与 CSV 读写。

#include "match_report.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <random>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "parse/integer.h"

namespace benchmark {
namespace {

/// @brief 95% 双侧正态分位数，用于 Wilson 区间。
constexpr double kZ95 = 1.96;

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
    // 各分片的组号都从 0 开始，分块时须同时区分 AI 种子。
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

}  // namespace

bool report_csv(const std::vector<std::string>& paths) {
    Summary summary;
    for (const std::string& path : paths) {
        for (const Row& row : read_csv(path)) {
            tally(summary, row);
        }
    }
    const std::string setups = "来源=" + std::to_string(paths.size()) + " 个 CSV";
    print_summary("报告模式", setups, summary);
    return summary.errors == 0;
}

void report_match(const Options& options, const MatchConfig& config, const MatchResult& result) {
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
    setups << "局数=" << config.games << " 种子=" << std::to_string(config.ai_seed)
           << " 布阵A=" << describe_layout_source(options.layouts_a)
           << " 布阵B=" << describe_layout_source(options.layouts_b)
           << " 手数上限=" << config.max_plies << " 配对=是 播种=每局";
    if (!config.starts.empty()) {
        setups << " 起点=" << config.starts.size() << " 个局面";
    }
    print_summary(players, setups.str(), summary);
    std::cout << std::fixed << std::setprecision(2) << "总耗时=" << result.elapsed_ms / 1000.0
              << " s\n";

    if (!options.csv_path.empty()) {
        std::ostringstream spec;
        spec << "a=" << describe_player(config.a) << " b=" << describe_player(config.b)
             << " games=" << config.games << " seed=" << std::to_string(config.ai_seed)
             << " layouts_a=" << describe_layout_source(options.layouts_a)
             << " layouts_b=" << describe_layout_source(options.layouts_b)
             << " max_plies=" << config.max_plies << " paired=on";
        if (!config.starts.empty()) {
            spec << " starts=" << config.starts.size();
        }
        write_csv(options.csv_path, spec.str(), rows, config.layouts_a, config.layouts_b);
    }
}

}  // namespace benchmark
