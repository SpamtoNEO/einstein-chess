/// @file tests/ai_level_test.cpp
/// @brief AI 档位回归：默认档、显式档位分发与公共契约。
///
/// 这里不评价各档的棋力强弱（那需要成规模的整局统计），只固化接口契约：
/// 省略档位等于传 kDefaultLevel；显式档位必须真的走到对应实现；非法档位抛异常。

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "ai/ai.h"
#include "ai/ntuple.h"
#include "core/board.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "game_fixture.h"
#include "test_support.h"

using test_support::expect;

namespace {

/// @brief 测试用零权重文件；放在测试的当前工作目录（构建目录）下。
constexpr const char* kNtuplePath = "test_ai_level_ntuple.bin";

// 红方 1 号在 (3,3)，可以斜进 (4,4) 一步获胜；随机档在该局面也有多个候选。
core::GameState make_state() {
    core::GameState state = test_support::make_thinking_state(core::Side::Red, 1);
    test_support::put_piece(state, {3, 3}, core::Side::Red, 1);
    test_support::put_piece(state, {0, 4}, core::Side::Blue, 1);
    test_support::put_piece(state, {1, 4}, core::Side::Blue, 2);
    return state;
}

bool is_legal(const core::GameState& state, const core::Move& move) {
    return core::rules::check_move(state.rules_view(), move.from, move.to).empty();
}

/// @brief 按档位决策；档位预设不包含需要权重文件的评估实验。
core::Move decide_any(const core::GameState& state, ai::Level level) {
    return ai::decide_move(state, level);
}

bool rejects_bad_phase(ai::Level level) {
    core::GameState idle;
    try {
        [[maybe_unused]] const core::Move ignored = ai::decide_move(idle, level);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

}  // namespace

int main() {
    std::remove(kNtuplePath);
    {
        ai::detail::NtupleWeights weights;
        weights.save(kNtuplePath);
    }

    const core::GameState state = make_state();

    // 1. 默认档必须是期望搜索档；档位列表、元数据表与解析接口必须一致。
    expect(ai::kDefaultLevel == ai::Level::Search, "默认档指向期望搜索档");
    expect(ai::kBotzoneConfig.expectiminimax.node_budget == 0,
           "Botzone 配置不限节点，改由墙钟把时间用满");
    expect(ai::kBotzoneConfig.expectiminimax.time_budget_ms > 0,
           "Botzone 配置设置墙钟预算以避开平台硬时限");
    expect(ai::kBotzoneConfig.expectiminimax.max_depth == 8, "Botzone 配置保留深度上限作为保险");
    expect(ai::kBotzoneConfig.expectiminimax.min_depth == 4,
           "Botzone 配置的回退深度保证预算耗尽时仍有一手完整着法");
    expect(ai::is_valid_player_config(ai::kBotzoneConfig), "Botzone 配置是合法组合");

    {
        // MCTS 与 Graph 的参数也要拦：以前只看期望搜索，非法组合能一路走到运行时。
        ai::PlayerConfig config = ai::kLevelPresets[0].config;
        config.search = ai::SearchKind::Mcts;
        config.mcts = ai::MctsConfig{};
        expect(ai::is_valid_player_config(config), "默认 MCTS 参数合法");
        config.mcts.playouts = 0;
        expect(!ai::is_valid_player_config(config), "playouts 为 0 的组合被拒绝");
        config.mcts = ai::MctsConfig{};
        config.mcts.leaf_search_depth = -1;
        expect(!ai::is_valid_player_config(config), "叶搜索深度为负的组合被拒绝");
        config.mcts = ai::MctsConfig{};
        config.mcts.leaf_search_depth = 9;
        expect(!ai::is_valid_player_config(config), "叶搜索深度超过 8 的组合被拒绝");
        config.mcts = ai::MctsConfig{};
        config.mcts.exploration = 0.0;
        expect(!ai::is_valid_player_config(config), "探索系数为 0 的组合被拒绝");
        config.mcts = ai::MctsConfig{};
        config.graph = ai::GraphConfig{};
        expect(ai::is_valid_player_config(config), "默认 Graph 参数合法");
        config.graph.max_nodes = 0;
        expect(!ai::is_valid_player_config(config), "图节点数为 0 的组合被拒绝");
    }
    expect(ai::kAllLevels.size() == ai::kLevelPresets.size(), "档位列表与预设表长度一致");
    for (const ai::LevelPreset& preset : ai::kLevelPresets) {
        expect(preset.config.expectiminimax.time_budget_ms == 0,
               "界面档位不得设墙钟预算，否则同一局面会因机器负载走出不同着法");
    }
    for (std::size_t i = 0; i < ai::kLevelPresets.size(); ++i) {
        const ai::LevelPreset& info = ai::kLevelPresets[i];
        expect(ai::kAllLevels[i] == info.level, "档位列表顺序与元数据表一致");
        expect(ai::is_valid_level(info.level), "元数据表中的档位都是合法档位");
        expect(!info.token.empty(), "档位 token 非空");
        expect(!info.name.empty(), "档位展示名非空");
        expect(ai::level_name(info.level) == std::string(info.name), "展示名来自元数据表");
        expect(ai::level_token(info.level) == info.token, "token 来自元数据表");
        expect(ai::parse_level_token(info.token) == info.level, "token 可以解析回档位");

        std::string upper(info.token);
        for (char& ch : upper) {
            ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        }
        expect(ai::parse_level_token(upper) == info.level, "token 解析不区分大小写");

        for (std::size_t j = 0; j < i; ++j) {
            expect(info.token != ai::kLevelPresets[j].token, "档位 token 互不重复");
        }
    }
    expect(!ai::parse_level_token("").has_value(), "空 token 不能解析成档位");
    expect(!ai::parse_level_token("unknown").has_value(), "未知 token 不能解析成档位");
    expect(ai::level_name(static_cast<ai::Level>(99)) == "未知", "越界档位显示未知");
    expect(ai::level_token(static_cast<ai::Level>(99)).empty(), "越界档位没有 token");

    // 1b. 两套预算口径各自固定：字段默认值是基准口径（匹配赛与文档数字按它测），
    //     预设是可玩口径（参考机每手 p95 约 100 ms）。改动任何一边都要同时更新另一边。
    expect(ai::MctsConfig{}.playouts == 4000, "MCTS 基准预算为 4000");
    expect(ai::GraphConfig{}.max_nodes == 50000, "图搜索基准预算为 50000");
    const ai::PlayerConfig* graph_preset = ai::level_preset(ai::Level::Graph);
    const ai::PlayerConfig* mcts_preset = ai::level_preset(ai::Level::Mcts);
    const ai::PlayerConfig* search_preset = ai::level_preset(ai::Level::Search);
    expect(graph_preset != nullptr && mcts_preset != nullptr && search_preset != nullptr,
           "三种搜索档位都有预设");
    if (graph_preset != nullptr && mcts_preset != nullptr && search_preset != nullptr) {
        expect(graph_preset->graph.max_nodes == 20000, "图搜索档位预算为 20000");
        expect(mcts_preset->mcts.playouts == 1500, "MCTS 档位预算为 1500");
        expect(search_preset->expectiminimax.max_depth == 5, "搜索档位深度为 5");
    }

    // 1c. 预设、搜索/评估 token 与组合展示名必须互相对得上。
    for (const ai::LevelPreset& preset : ai::kLevelPresets) {
        expect(ai::is_valid_player_config(preset.config), "预设组合合法");
        expect(ai::player_name(preset.config) == std::string(preset.name),
               std::string("组合展示名与预设一致：") + std::string(preset.name));
    }
    expect(ai::parse_search_token("RANDOM") == ai::SearchKind::Random, "搜索 token 不区分大小写");
    expect(ai::parse_search_token("search") == ai::SearchKind::Expectiminimax,
           "search 解析为期望搜索");
    expect(ai::parse_search_token("mcts") == ai::SearchKind::Mcts, "mcts 解析为 MCTS");
    expect(ai::parse_search_token("graph") == ai::SearchKind::Graph, "graph 解析为有界图搜索");
    expect(ai::parse_eval_token("RACE") == ai::EvalKind::Race, "race 解析为竞速表");
    expect(ai::parse_eval_token("ntuple") == ai::EvalKind::Ntuple, "ntuple 解析为 n-tuple");
    expect(!ai::parse_search_token("").has_value(), "空搜索 token 被拒绝");
    expect(!ai::parse_eval_token("unknown").has_value(), "未知评估 token 被拒绝");

    // 1d. PlayerConfig 是统一入口：能表达随机、期望搜索、MCTS 的组合。
    {
        ai::set_random_seed(7);
        const core::Move by_random = ai::decide_move(
            state, ai::PlayerConfig{ai::SearchKind::Random, ai::EvalKind::Race, {}, {}, {}});
        expect(is_legal(state, by_random), "PlayerConfig 随机档返回合法着法");

        ai::SearchConfig search;
        search.max_depth = 2;
        const core::Move by_search = ai::decide_move(
            state,
            ai::PlayerConfig{ai::SearchKind::Expectiminimax, ai::EvalKind::Race, search, {}, {}});
        expect(is_legal(state, by_search), "PlayerConfig 期望搜索返回合法着法");

        ai::MctsConfig mcts;
        mcts.playouts = 200;
        mcts.leaf_search_depth = 1;
        const core::Move by_mcts = ai::decide_move(
            state, ai::PlayerConfig{ai::SearchKind::Mcts, ai::EvalKind::Race, {}, mcts, {}});
        expect(is_legal(state, by_mcts), "PlayerConfig MCTS 返回合法着法");

        ai::SearchConfig ntuple_search;
        ntuple_search.max_depth = 2;
        const core::Move by_search_ntuple =
            ai::decide_move(state, ai::PlayerConfig{ai::SearchKind::Expectiminimax,
                                                    ai::EvalKind::Ntuple,
                                                    ntuple_search,
                                                    {},
                                                    kNtuplePath});
        expect(is_legal(state, by_search_ntuple), "PlayerConfig 期望搜索 + n-tuple 返回合法着法");

        const core::Move by_mcts_ntuple = ai::decide_move(
            state,
            ai::PlayerConfig{ai::SearchKind::Mcts, ai::EvalKind::Ntuple, {}, mcts, kNtuplePath});
        expect(is_legal(state, by_mcts_ntuple), "PlayerConfig MCTS + n-tuple 返回合法着法");

        ai::PlayerConfig illegal;
        illegal.search = ai::SearchKind::Random;
        illegal.eval = ai::EvalKind::Ntuple;
        bool illegal_threw = false;
        try {
            [[maybe_unused]] const core::Move ignored = ai::decide_move(state, illegal);
        } catch (const std::invalid_argument&) {
            illegal_threw = true;
        }
        expect(illegal_threw, "随机档与 n-tuple 的组合被拒绝");
    }

    // 2. 省略档位与显式传默认档必须走出同一步（固定种子下完全可复现）。
    ai::set_random_seed(2026);
    const core::Move by_default = ai::decide_move(state);
    ai::set_random_seed(2026);
    const core::Move by_latest = ai::decide_move(state, ai::kDefaultLevel);
    expect(by_default == by_latest, "省略档位与显式传 kDefaultLevel 结果一致");

    // 3. 每个档位都必须基于 core 的合法着法集合做选择。
    for (ai::Level level : ai::kAllLevels) {
        ai::set_random_seed(7);
        const core::Move move = decide_any(state, level);
        expect(is_legal(state, move),
               std::string("所选档位返回合法着法：") + ai::level_name(level));
    }

    // 4. 所有会搜索的档位都必须抓住一步获胜；随机档不在其列。
    {
        const core::Move expected{{3, 3}, {4, 4}};
        for (ai::Level level : ai::kAllLevels) {
            if (level == ai::Level::Random) {
                continue;
            }
            ai::set_random_seed(7);
            const core::Move move = decide_any(state, level);
            expect(move == expected,
                   std::string("搜索档不会放弃一步获胜：") + ai::level_name(level));
        }
    }

    // 5. 随机档：同一种子重放必须得到同一步，证明档位分发接入了共享随机源。
    {
        ai::set_random_seed(123);
        const core::Move first = ai::decide_move(state, ai::Level::Random);
        ai::set_random_seed(123);
        const core::Move second = ai::decide_move(state, ai::Level::Random);
        expect(first == second, "随机档在固定种子下可复现");
    }

    // 5b. 布阵固定；走子仍按“种子 + 局面”现构造，重设种子可重放。
    {
        const auto layout = ai::decide_layout();
        expect(layout == ai::kDefaultLayout, "布阵使用固定排列");

        ai::set_random_seed(999);
        expect(ai::decide_layout() == layout, "布阵与种子无关");

        auto sorted_layout = layout;
        std::sort(sorted_layout.begin(), sorted_layout.end());
        const std::array<int, core::Board::kChessCount> expected_layout{1, 2, 3, 4, 5, 6};
        expect(sorted_layout == expected_layout, "布阵是 1~6 的排列");

        ai::set_random_seed(777);
        const core::Move random_first = ai::decide_move(state, ai::Level::Random);
        const core::Move random_second = ai::decide_move(state, ai::Level::Random);
        expect(random_first == random_second, "随机档重复决策不漂移");

        const core::Move search_first = ai::decide_move(state, ai::Level::Search);
        const core::Move search_second = ai::decide_move(state, ai::Level::Search);
        expect(search_first == search_second, "期望搜索档的平局抽签不随调用次数漂移");

        ai::set_random_seed(777);
        expect(ai::decide_move(state, ai::Level::Random) == random_first,
               "重设种子后随机档结果一致");
        expect(ai::decide_move(state, ai::Level::Search) == search_first,
               "重设种子后期望搜索档结果一致");
    }

    // 6. 越界的档位值必须显式拒绝，而不是静默降级到某个档位。
    {
        bool unknown_threw = false;
        try {
            [[maybe_unused]] const core::Move ignored =
                ai::decide_move(state, static_cast<ai::Level>(99));
        } catch (const std::invalid_argument&) {
            unknown_threw = true;
        }
        expect(unknown_threw, "未知档位被拒绝");
    }

    // 7. 各档位的阶段校验保持一致。
    for (const ai::Level level : ai::kAllLevels) {
        expect(rejects_bad_phase(level),
               std::string("档位拒绝非思考阶段：") + ai::level_name(level));
    }

    std::remove(kNtuplePath);

    return test_support::finish();
}
