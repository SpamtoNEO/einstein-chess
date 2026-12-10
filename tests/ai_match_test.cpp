/// @file tests/ai_match_test.cpp
/// @brief 棋力匹配执行器的配对、复现、布阵绑定与参数校验。
///
/// 这里只验证执行器契约，不评价两方棋力；棋力比较由 einstein_match 输出。

#include <cstddef>
#include <stdexcept>
#include <string_view>

#include "ai/ai.h"
#include "core/types.h"
#include "match_runner.h"
#include "start_position.h"
#include "test_support.h"

using test_support::expect;

namespace {

/// 4 局、2 个布阵、配对模式的基准配置；两方都用随机档，保证测试不依赖搜索耗时。
benchmark::MatchConfig make_config() {
    benchmark::MatchConfig config;
    config.a = ai::PlayerConfig{ai::SearchKind::Random, ai::EvalKind::Race, {}, {}, {}};
    config.b = ai::PlayerConfig{ai::SearchKind::Random, ai::EvalKind::Race, {}, {}, {}};
    config.games = 4;
    config.ai_seed = 123;
    config.dice_seed = 456;
    config.layouts_a = {benchmark::Layout{1, 2, 3, 4, 5, 6}, benchmark::Layout{6, 5, 4, 3, 2, 1}};
    config.layouts_b = {benchmark::Layout{1, 2, 3, 4, 5, 6}, benchmark::Layout{6, 5, 4, 3, 2, 1}};
    config.max_plies = 160;
    config.paired = true;
    config.seed_policy = benchmark::SeedPolicy::PerGame;
    return config;
}

/// 断言 run_match 在开赛前拒绝非法配置。
void expect_invalid(const benchmark::MatchConfig& config, std::string_view what) {
    bool threw = false;
    try {
        [[maybe_unused]] const benchmark::MatchResult ignored = benchmark::run_match(config);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, what);
}

}  // namespace

int main() {
    const benchmark::MatchConfig config = make_config();

    // 1. 配对结构：同组共用种子与布阵，红蓝互换，结果计数守恒。
    const benchmark::MatchResult first = benchmark::run_match(config);
    expect(first.games.size() == 4, "配对赛记录 4 局");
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

    // 2. 同配置重跑必须得到同一批结果。
    const benchmark::MatchResult second = benchmark::run_match(config);
    expect(first.a_wins == second.a_wins && first.b_wins == second.b_wins &&
               first.draws == second.draws && first.errors == second.errors,
           "同配置重跑计数一致");
    for (std::size_t i = 0; i < first.games.size(); ++i) {
        expect(first.games[i].winner == second.games[i].winner, "同配置重跑胜者一致");
        expect(first.games[i].plies == second.games[i].plies, "同配置重跑手数一致");
        expect(first.games[i].aborted == second.games[i].aborted, "同配置重跑中断标记一致");
    }

    // 3. 逐手耗时：每走一手记一条，且都是非负数。
    for (const benchmark::GameRecord& game : first.games) {
        expect(game.move_ms.size() == static_cast<std::size_t>(game.plies), "逐手耗时条数等于手数");
        for (const double ms : game.move_ms) {
            expect(ms >= 0.0, "逐手耗时非负");
        }
    }

    // 4. 布阵按玩家绑定：A、B 使用不同集合时，各自只轮换自己的集合。
    benchmark::MatchConfig bound = make_config();
    bound.layouts_a = {benchmark::Layout{1, 2, 3, 4, 5, 6}, benchmark::Layout{6, 5, 4, 3, 2, 1}};
    bound.layouts_b = {benchmark::Layout{2, 1, 4, 3, 6, 5}};
    const benchmark::MatchResult bound_result = benchmark::run_match(bound);
    expect(bound_result.errors == 0, "不同布阵集合不产生异常");
    for (const benchmark::GameRecord& game : bound_result.games) {
        expect(game.layout_b_index == std::size_t{0}, "B 方只有一个布阵，始终用它");
    }
    expect(bound_result.games[0].layout_a_index == std::size_t{0} &&
               bound_result.games[2].layout_a_index == std::size_t{1},
           "A 方布阵按组独立轮换");

    // 5. Once 只播种一次，逐局记录都指向同一个基准种子。
    benchmark::MatchConfig once = make_config();
    once.seed_policy = benchmark::SeedPolicy::Once;
    const benchmark::MatchResult once_result = benchmark::run_match(once);
    expect(once_result.errors == 0, "整批播种不产生异常");
    for (const benchmark::GameRecord& game : once_result.games) {
        expect(game.ai_seed == once.ai_seed, "整批播种的逐局记录使用基准种子");
    }

    // 6. 非法配置在开赛前拒绝，而不是跑出半批结果。
    benchmark::MatchConfig bad = config;
    bad.games = 3;
    expect_invalid(bad, "配对模式拒绝奇数局数");

    bad = config;
    bad.games = 0;
    expect_invalid(bad, "拒绝零局数");

    bad = config;
    bad.max_plies = 0;
    expect_invalid(bad, "拒绝零手数上限");

    bad = config;
    bad.layouts_a.clear();
    expect_invalid(bad, "拒绝空的 A 方布阵");

    bad = config;
    bad.layouts_b.clear();
    expect_invalid(bad, "拒绝空的 B 方布阵");

    bad = config;
    bad.layouts_a = {benchmark::Layout{1, 1, 2, 3, 4, 5}};
    expect_invalid(bad, "拒绝重复编号的布阵");

    bad = config;
    bad.a.search = static_cast<ai::SearchKind>(99);
    expect_invalid(bad, "拒绝非法搜索算法");

    bad = config;
    bad.a = ai::PlayerConfig{ai::SearchKind::Random, ai::EvalKind::Ntuple, {}, {}, {}};
    expect_invalid(bad, "拒绝随机档配 n-tuple 评估");

    // 7. 起始局面：文本往返、非法行拒绝、从指定局面开局。
    std::string start_error;
    core::GameState parsed;
    expect(benchmark::parse_start("red;;;;;;;;4", parsed, start_error) == false,
           "拒绝格子数不对的起始局面");
    expect(benchmark::parse_start("green;...", parsed, start_error) == false, "拒绝非法行棋方");

    // 红方 1 号在 (3,3)、蓝方 6 号在 (2,2)、骰出 1：红方一步进角即可获胜。
    core::GameState win_in_one;
    win_in_one.board = core::Board{};
    win_in_one.board.at(core::Pos{3, 3}) = core::Piece{core::Side::Red, 1};
    win_in_one.board.at(core::Pos{2, 2}) = core::Piece{core::Side::Blue, 6};
    win_in_one.player1_side = core::Side::Red;
    win_in_one.current_side = core::Side::Red;
    win_in_one.phase = core::thinking_phase_for(core::Side::Red, core::Side::Red);
    win_in_one.current_dice = 1;
    win_in_one.player1_ready = true;
    win_in_one.player2_ready = true;

    const std::string start_text = benchmark::format_start(win_in_one);
    core::GameState round_trip;
    expect(benchmark::parse_start(start_text, round_trip, start_error), "起始局面文本可以往返解析");
    expect(round_trip.current_side == core::Side::Red, "往返后行棋方一致");
    expect(round_trip.current_dice.value_or(0) == 1, "往返后骰点一致");
    expect(round_trip.board.at(core::Pos{3, 3}).id == 1, "往返后红方 1 号位置一致");

    // 起始局面自带棋盘，布阵来源不参与：即使两个布阵集合为空也必须能跑。
    benchmark::MatchConfig from_start = make_config();
    from_start.a = ai::PlayerConfig{
        ai::SearchKind::Expectiminimax, ai::EvalKind::Race, ai::SearchConfig{4, 1}, {}, {}};
    from_start.b = from_start.a;
    from_start.games = 2;
    from_start.layouts_a.clear();
    from_start.layouts_b.clear();
    from_start.starts = {win_in_one};
    const benchmark::MatchResult start_result = benchmark::run_match(from_start);
    expect(start_result.errors == 0, "从起始局面开局不产生异常");
    expect(start_result.a_wins == 1 && start_result.b_wins == 1,
           "同一起始局面下双方各胜一局（换边）");
    expect(start_result.games[0].plies == 1 && start_result.games[1].plies == 1,
           "起始局面离终局只有一手");
    for (const benchmark::GameRecord& game : start_result.games) {
        expect(!game.layout_a_index.has_value() && !game.layout_b_index.has_value(),
               "从起始局面开局时没有布阵下标");
    }

    core::GameState no_dice = win_in_one;
    no_dice.current_dice.reset();
    no_dice.phase = core::Phase::ThrowingDice;
    benchmark::MatchConfig bad_start = from_start;
    bad_start.starts = {no_dice};
    expect_invalid(bad_start, "拒绝没有骰点的起始局面");

    return test_support::finish();
}
