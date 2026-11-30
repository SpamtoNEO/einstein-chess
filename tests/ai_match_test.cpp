/// @file tests/ai_match_test.cpp
/// @brief 棋力匹配执行器的配对、复现与参数校验。
///
/// 这里只验证执行器契约，不评价两方棋力；棋力比较由 einstein_match 输出。

#include <cstddef>
#include <stdexcept>
#include <string_view>

#include "ai/ai.h"
#include "core/types.h"
#include "match_runner.h"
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
    config.layouts = {benchmark::Layout{1, 2, 3, 4, 5, 6}, benchmark::Layout{6, 5, 4, 3, 2, 1}};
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
    expect(first.games[0].layout_index == first.games[1].layout_index, "同组共用布阵");
    expect(first.games[0].a_side == core::Side::Red, "偶数局 A 方执红");
    expect(first.games[1].a_side == core::Side::Blue, "奇数局 A 方执蓝");
    expect(first.games[2].layout_index == 1 && first.games[3].layout_index == 1,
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

    // 3. Once 只播种一次，逐局记录都指向同一个基准种子。
    benchmark::MatchConfig once = make_config();
    once.seed_policy = benchmark::SeedPolicy::Once;
    const benchmark::MatchResult once_result = benchmark::run_match(once);
    expect(once_result.errors == 0, "整批播种不产生异常");
    for (const benchmark::GameRecord& game : once_result.games) {
        expect(game.ai_seed == once.ai_seed, "整批播种的逐局记录使用基准种子");
    }

    // 4. 非法配置在开赛前拒绝，而不是跑出半批结果。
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
    bad.layouts.clear();
    expect_invalid(bad, "拒绝空布阵集合");

    bad = config;
    bad.layouts = {benchmark::Layout{1, 1, 2, 3, 4, 5}};
    expect_invalid(bad, "拒绝重复编号的布阵");

    bad = config;
    bad.a.search = static_cast<ai::SearchKind>(99);
    expect_invalid(bad, "拒绝非法搜索算法");

    bad = config;
    bad.a = ai::PlayerConfig{ai::SearchKind::Random, ai::EvalKind::Ntuple, {}, {}, {}};
    expect_invalid(bad, "拒绝随机档配 n-tuple 评估");

    return test_support::finish();
}
