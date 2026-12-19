/// @file tests/ai/ai_match_test.cpp
/// @brief 验证配对换边、随机序列复现、布阵归属和开赛前校验。

#include <cstddef>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "ai/ai.h"
#include "core/types.h"
#include "match_options.h"
#include "match_report.h"
#include "match_runner.h"
#include "start_position.h"
#include "test_directory.h"
#include "test_support.h"

using test_support::expect;

namespace {

// 双方都用随机档，配对和布阵轮换不受搜索耗时影响。
benchmark::MatchConfig make_config() {
    benchmark::MatchConfig config;
    config.a = ai::PlayerConfig{ai::SearchKind::Random};
    config.b = ai::PlayerConfig{ai::SearchKind::Random};
    config.games = 4;
    config.ai_seed = 123;
    config.dice_seed = 456;
    config.layouts_a = {core::Board::Layout{1, 2, 3, 4, 5, 6},
                        core::Board::Layout{6, 5, 4, 3, 2, 1}};
    config.layouts_b = {core::Board::Layout{1, 2, 3, 4, 5, 6},
                        core::Board::Layout{6, 5, 4, 3, 2, 1}};
    config.max_plies = 160;
    return config;
}

void expect_invalid(const benchmark::MatchConfig& config, std::string_view what) {
    bool threw = false;
    try {
        [[maybe_unused]] const benchmark::MatchResult ignored = benchmark::run_match(config);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, what);
}

void check_paired_games() {
    const benchmark::MatchConfig config = make_config();

    // 配对结构：同组共用种子与布阵，红蓝互换，结果计数守恒。
    const benchmark::MatchResult first = benchmark::run_match(config);
    expect(first.games.size() == 4, "配对赛记录 4 局");
    if (first.games.size() != 4) {
        return;
    }
    expect(first.a_wins + first.b_wins + first.draws + first.errors == 4, "胜负和异常计数守恒");
    expect(first.errors == 0, "随机对随机不产生异常");
    expect(first.games[0].group == 0 && first.games[1].group == 0, "前两局属于同一配对组");
    expect(first.games[2].group == 1 && first.games[3].group == 1, "后两局属于同一配对组");
    expect(first.games[0].dice_seed == first.games[1].dice_seed, "同组共用骰子种子");
    expect(first.games[0].ai_seed == first.games[1].ai_seed, "同组共用 AI 种子");
    expect(first.games[0].layout_a_index == first.games[1].layout_a_index, "同组共用 A 方布阵");
    expect(first.games[0].layout_b_index == first.games[1].layout_b_index, "同组共用 B 方布阵");
    expect(first.games[0].a_side == core::Side::Red, "偶数局 A 方执红");
    expect(first.games[1].a_side == core::Side::Blue, "奇数局 A 方执蓝");
    expect(first.games[2].layout_a_index == std::size_t{1} &&
               first.games[3].layout_a_index == std::size_t{1},
           "第二组轮换到第二个布阵");
    expect(first.games[0].ai_seed == config.ai_seed, "第一组使用基准种子");
    expect(first.games[2].ai_seed == config.ai_seed + 1, "第二组种子递增");

    // 同配置重跑必须得到同一批结果。
    const benchmark::MatchResult second = benchmark::run_match(config);
    expect(first.a_wins == second.a_wins && first.b_wins == second.b_wins &&
               first.draws == second.draws && first.errors == second.errors &&
               first.games.size() == second.games.size(),
           "同配置重跑计数一致");
    for (std::size_t i = 0; i < first.games.size() && i < second.games.size(); ++i) {
        expect(first.games[i].winner == second.games[i].winner, "同配置重跑胜者一致");
        expect(first.games[i].plies == second.games[i].plies, "同配置重跑手数一致");
        expect(first.games[i].aborted == second.games[i].aborted, "同配置重跑中断标记一致");
    }

    // 逐手耗时：每走一手记一条，且都是非负数。
    for (const auto& game : first.games) {
        expect(game.move_ms.size() == static_cast<std::size_t>(game.plies), "逐手耗时条数等于手数");
        for (const double ms : game.move_ms) {
            expect(ms >= 0.0, "逐手耗时非负");
        }
    }
}

void check_ply_storage() {
    auto config = make_config();
    config.max_plies = static_cast<int>(core::kMaxMoves);
    const auto normal = benchmark::run_match(config);
    config.max_plies = benchmark::kMaxPlies;
    const auto large = benchmark::run_match(config);
    expect(large.games.size() == normal.games.size(), "调高手数上限不改变对局数");
    for (std::size_t i = 0; i < large.games.size() && i < normal.games.size(); ++i) {
        const auto& game = large.games[i];
        const auto& reference = normal.games[i];
        expect(game.winner == reference.winner && game.plies == reference.plies &&
                   game.move_ms.size() == reference.move_ms.size(),
               "超过棋规上界的手数限制不影响结果和样本数");
        expect(game.move_ms.capacity() == reference.move_ms.capacity(),
               "逐手耗时的预留空间不随过大的手数上限增长");
    }
}

void check_seed_report() {
    const test_support::TestDirectory sandbox;
    const auto config = make_config();
    benchmark::Options options;
    options.layouts_a.count = static_cast<int>(config.layouts_a.size());
    options.layouts_b.count = static_cast<int>(config.layouts_b.size());
    options.csv_path = "seeds.csv";
    benchmark::report_match(options, config, benchmark::run_match(config));
    try {
        expect(benchmark::report_csv({options.csv_path}), "AI 和骰子独立播种的报告可以读回");
    } catch (const std::runtime_error& error) {
        expect(false, error.what());
    }
}

void check_csv_created_during_match() {
    const test_support::TestDirectory sandbox;
    benchmark::Options options;
    options.a = options.b = ai::PlayerConfig{ai::SearchKind::Random};
    options.games = 2;
    options.csv_path = "late.csv";
    benchmark::MatchConfig config;
    std::string error;
    if (!benchmark::configure_match(options, config, error)) {
        expect(false, error);
        return;
    }
    const auto result = benchmark::run_match(config);
    std::ofstream(options.csv_path) << "original";
    bool rejected = false;
    try {
        benchmark::report_match(options, config, result);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    std::string contents;
    std::getline(std::ifstream(options.csv_path), contents);
    expect(rejected && contents == "original", "比赛期间出现的同名文件也不能覆盖");
}

void check_layout_counts() {
    const auto check = [](benchmark::LayoutKind kind, int limit) {
        benchmark::Options options;
        options.layouts_b.kind = kind;
        benchmark::MatchConfig config;
        std::string error;
        for (const int count : {1, limit}) {
            options.layouts_b.count = count;
            expect(benchmark::configure_match(options, config, error) &&
                       config.layouts_b.size() == static_cast<std::size_t>(count),
                   "布阵数量的两个端点都能展开");
        }
        const auto previous = config.layouts_b;
        options.games += 2;
        for (const int count : {-1, 0, limit + 1}) {
            options.layouts_b.count = count;
            error.clear();
            expect(!benchmark::configure_match(options, config, error) && !error.empty() &&
                       config.games != options.games && config.layouts_b == previous,
                   "直接传入越界布阵数量时拒绝，并保留旧配置");
        }
    };
    check(benchmark::LayoutKind::Builtin, static_cast<int>(benchmark::kDefaultLayouts.size()));
    check(benchmark::LayoutKind::Random, static_cast<int>(benchmark::kAllLayouts));
}

void check_layout_rotation() {
    benchmark::MatchConfig bound = make_config();
    bound.layouts_b = {core::Board::Layout{2, 1, 4, 3, 6, 5}};
    const benchmark::MatchResult bound_result = benchmark::run_match(bound);
    expect(bound_result.errors == 0, "不同布阵集合不产生异常");
    for (const auto& game : bound_result.games) {
        expect(game.layout_b_index == std::size_t{0}, "B 方只有一个布阵，始终用它");
    }
    expect(bound_result.games.size() == 4 &&
               bound_result.games[0].layout_a_index == std::size_t{0} &&
               bound_result.games[2].layout_a_index == std::size_t{1},
           "A 方布阵按组独立轮换");
}

void check_invalid_configs() {
    benchmark::MatchConfig bad = make_config();
    bad.games = 3;
    expect_invalid(bad, "配对模式拒绝奇数局数");

    bad = make_config();
    bad.games = 0;
    expect_invalid(bad, "拒绝零局数");

    bad = make_config();
    bad.max_plies = 0;
    expect_invalid(bad, "拒绝零手数上限");

    bad = make_config();
    bad.layouts_a.clear();
    expect_invalid(bad, "拒绝空的 A 方布阵");

    bad = make_config();
    bad.layouts_b.clear();
    expect_invalid(bad, "拒绝空的 B 方布阵");

    bad = make_config();
    bad.layouts_a = {core::Board::Layout{1, 1, 2, 3, 4, 5}};
    expect_invalid(bad, "拒绝重复编号的布阵");

    bad = make_config();
    bad.a.search = static_cast<ai::SearchKind>(99);
    expect_invalid(bad, "拒绝非法搜索算法");

    bad = make_config();
    bad.a = ai::PlayerConfig{ai::SearchKind::Random, ai::EvalKind::Ntuple};
    expect_invalid(bad, "拒绝随机档配 n-tuple 评估");
}

void check_start_position() {
    std::string start_error;
    core::GameState parsed;
    expect(!benchmark::parse_start("red;;;;;;;;4", parsed, start_error),
           "拒绝格子数不对的起始局面");
    expect(!benchmark::parse_start("green;...", parsed, start_error), "拒绝非法行棋方");

    // 红方 1 号在 (3,3)、蓝方 6 号在 (2,2)、骰出 1：红方一步进角即可获胜。
    core::GameState win_in_one;
    win_in_one.board = core::Board{};
    win_in_one.board.at(core::Pos{3, 3}) = core::Piece{core::Side::Red, 1};
    win_in_one.board.at(core::Pos{2, 2}) = core::Piece{core::Side::Blue, 6};
    win_in_one.player1_side = core::Side::Red;
    win_in_one.current_side = core::Side::Red;
    win_in_one.phase = core::Phase::Thinking;
    win_in_one.current_dice = 1;
    win_in_one.player1_ready = true;
    win_in_one.player2_ready = true;

    const std::string start_text = benchmark::format_start(win_in_one);
    const auto first_24 = start_text.substr(0, start_text.rfind(','));
    const auto die = start_text.substr(start_text.rfind(';'));
    for (const std::string ending : {"", ",.,", ",.,."}) {
        const auto invalid = first_24 + ending + die;
        expect(!benchmark::parse_start(invalid, parsed, start_error), "拒绝缺格、末尾空字段或多格");
    }
    core::GameState round_trip;
    expect(benchmark::parse_start(start_text, round_trip, start_error), "起始局面文本可以往返解析");
    expect(round_trip.current_side == core::Side::Red, "往返后行棋方一致");
    expect(round_trip.current_dice.value_or(0) == 1, "往返后骰点一致");
    expect(round_trip.board.at(core::Pos{3, 3}).id == 1, "往返后红方 1 号位置一致");

    // 起始局面自带棋盘，布阵来源不参与：即使两个布阵集合为空也必须能跑。
    benchmark::MatchConfig from_start = make_config();
    from_start.a = ai::PlayerConfig{};
    from_start.a.expectiminimax.max_depth = 4;
    from_start.b = from_start.a;
    from_start.games = 2;
    from_start.layouts_a.clear();
    from_start.layouts_b.clear();
    from_start.starts = {win_in_one};
    const benchmark::MatchResult start_result = benchmark::run_match(from_start);
    expect(start_result.errors == 0, "从起始局面开局不产生异常");
    expect(start_result.a_wins == 1 && start_result.b_wins == 1,
           "同一起始局面下双方各胜一局（换边）");
    expect(start_result.games.size() == 2 && start_result.games[0].plies == 1 &&
               start_result.games[1].plies == 1,
           "起始局面离终局只有一手");
    for (const auto& game : start_result.games) {
        expect(!game.layout_a_index.has_value() && !game.layout_b_index.has_value(),
               "从起始局面开局时没有布阵下标");
    }

    auto no_dice = win_in_one;
    no_dice.current_dice.reset();
    no_dice.phase = core::Phase::ThrowingDice;
    benchmark::MatchConfig bad_start = from_start;
    bad_start.starts = {no_dice};
    expect_invalid(bad_start, "拒绝没有骰点的起始局面");

    // 只打一个配对组，第二个起点不会被抽中，也应在开赛前校验。
    auto unready = win_in_one;
    unready.player2_ready = false;
    bad_start.starts = {win_in_one, unready};
    expect_invalid(bad_start, "开赛前检查所有指定起点的完整局面");

    const test_support::TestDirectory sandbox;
    benchmark::Options options;
    options.start_from = "start.txt";
    std::ofstream(options.start_from) << start_text << '\n';
    benchmark::MatchConfig reused;
    expect(benchmark::configure_match(options, reused, start_error) &&
               benchmark::configure_match(options, reused, start_error) &&
               reused.starts.size() == 1,
           "重新载入起点时不向上次结果追加");
    options.start_from = "missing.txt";
    options.games += 2;
    expect(!benchmark::configure_match(options, reused, start_error) &&
               reused.games != options.games && reused.starts.size() == 1,
           "起点加载失败时保留上一次完整配置");
    options.start_from.clear();
    expect(benchmark::configure_match(options, reused, start_error) && reused.starts.empty(),
           "改用布阵开局时不保留旧起点");
}

}  // namespace

int main() {
    check_paired_games();
    check_ply_storage();
    check_layout_rotation();
    check_layout_counts();
    check_invalid_configs();
    check_start_position();
    check_seed_report();
    check_csv_created_during_match();
    return test_support::finish();
}
