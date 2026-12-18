/// @file tests/ai/ai_level_test.cpp
/// @brief AI 档位回归：默认档、显式档位分发与公共契约。
///
/// 这里不评价各档的棋力强弱（那需要成规模的整局统计），只固化接口契约：
/// 省略档位等于传 kDefaultLevel；显式档位必须真的走到对应实现；非法档位抛异常。

#include <algorithm>
#include <cctype>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "ai/ai.h"
#include "ai/ntuple.h"
#include "ai/opponent.h"
#include "core/board.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "game_fixture.h"
#include "test_directory.h"
#include "test_support.h"

using test_support::expect;

namespace {

/// @brief 测试用零权重文件。
constexpr const char* kNtuplePath = "测试 权重.bin";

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

bool rejects_bad_phase(ai::Level level) {
    core::GameState idle;
    try {
        [[maybe_unused]] const core::Move ignored = ai::decide_move(idle, level);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void write_test_weights() {
    ai::detail::NtupleWeights weights;
    weights.save(kNtuplePath);
}

void check_default_budgets() {
    // 默认档必须是期望搜索档；档位列表、元数据表与解析接口必须一致。
    expect(ai::kDefaultLevel == ai::Level::Search, "默认档指向期望搜索档");
    const auto& online = ai::kBotzoneConfig.expectiminimax;
    expect(ai::kBotzoneConfig.search == ai::SearchKind::Expectiminimax &&
               online.time_budget_ms == 800 && online.min_depth == 4 && online.max_depth == 0 &&
               online.node_budget == 0,
           "Botzone 从第四层起搜，只设时间预算");
    const auto& desktop = ai::level_preset(ai::Level::Search)->expectiminimax;
    expect(desktop.max_depth == 5 && !desktop.has_budget(), "游戏搜索档固定五层，不受机器速度影响");
    expect(ai::is_valid_player_config(ai::kBotzoneConfig), "Botzone 配置是合法组合");
    expect(ai::kBotzoneConfig.endgame_enabled(), "Botzone 搜索启用四子表");
    expect(ai::PlayerConfig{}.use_endgame_table, "默认配置开启四子表");
    for (auto kind : {ai::SearchKind::Random, ai::SearchKind::Greedy, ai::SearchKind::Defense}) {
        expect(!ai::PlayerConfig{kind}.endgame_enabled(), "基线策略不查四子表");
    }
}

void check_search_parameters() {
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
    config.search = ai::SearchKind::Graph;
    config.graph = ai::GraphConfig{};
    expect(ai::is_valid_player_config(config), "默认 Graph 参数合法");
    config.graph.max_nodes = 0;
    expect(!ai::is_valid_player_config(config), "图节点数为 0 的组合被拒绝");
}

void check_preset_metadata() {
    expect(ai::kAllLevels.size() == ai::kLevelPresets.size(), "档位列表与预设表长度一致");
    for (std::size_t i = 0; i < ai::kLevelPresets.size(); ++i) {
        const ai::LevelPreset& info = ai::kLevelPresets[i];
        expect(ai::is_valid_player_config(info.config), "预设组合合法");
        expect(info.config.expectiminimax.time_budget_ms == 0,
               "界面档位不设时间预算，避免机器负载影响走法");
        expect(!info.hint.empty() &&
                   info.description().find(ai::player_name(info.config)) != std::string::npos,
               "预设说明同时给出走棋特点和实际算法");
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
}

void check_strategy_names() {
    // 预设名面向玩家，校验实际算法，计算预算可独立调整。
    const auto uses_search = [](ai::Level level, ai::SearchKind kind) {
        const auto* preset = ai::level_preset(level);
        return preset != nullptr && preset->search == kind;
    };
    expect(uses_search(ai::Level::Search, ai::SearchKind::Expectiminimax),
           "期望搜索档使用期望搜索");
    expect(uses_search(ai::Level::Mcts, ai::SearchKind::Mcts), "蒙特卡洛档使用 MCTS");
    expect(uses_search(ai::Level::Graph, ai::SearchKind::Graph), "图搜索档使用图搜索");
    expect(uses_search(ai::Level::Random, ai::SearchKind::Random), "随机档使用随机走子");
    expect(uses_search(ai::Level::Greedy, ai::SearchKind::Greedy), "只看一步使用贪婪策略");

    expect(ai::parse_search_token("RANDOM") == ai::SearchKind::Random, "搜索 token 不区分大小写");
    expect(ai::parse_search_token("search") == ai::SearchKind::Expectiminimax,
           "search 解析为期望搜索");
    expect(ai::parse_search_token("mcts") == ai::SearchKind::Mcts, "mcts 解析为 MCTS");
    expect(ai::parse_search_token("graph") == ai::SearchKind::Graph, "graph 解析为有界图搜索");
    expect(ai::parse_eval_token("RACE") == ai::EvalKind::Race, "race 解析为竞速表");
    expect(ai::parse_eval_token("ntuple") == ai::EvalKind::Ntuple, "ntuple 解析为 n-tuple");
    expect(!ai::parse_search_token("").has_value(), "空搜索 token 被拒绝");
    expect(!ai::parse_eval_token("unknown").has_value(), "未知评估 token 被拒绝");
}

void check_custom_players(const core::GameState& state) {
    // PlayerConfig 是统一入口：能表达随机、期望搜索、MCTS 的组合。
    ai::set_random_seed(7);
    const ai::PlayerConfig random{ai::SearchKind::Random};
    expect(is_legal(state, ai::decide_move(state, random)), "PlayerConfig 随机档返回合法着法");

    ai::PlayerConfig search;
    search.expectiminimax.max_depth = 2;
    expect(is_legal(state, ai::decide_move(state, search)), "PlayerConfig 期望搜索返回合法着法");

    ai::PlayerConfig mcts{ai::SearchKind::Mcts};
    mcts.mcts.playouts = 200;
    mcts.mcts.leaf_search_depth = 1;
    expect(is_legal(state, ai::decide_move(state, mcts)), "PlayerConfig MCTS 返回合法着法");

    search.eval = ai::EvalKind::Ntuple;
    search.weights_path = kNtuplePath;
    const ai::Opponent opponent(search);
    search.weights_path.clear();
    opponent.prepare();
    expect(!opponent.level() && opponent.config().weights_path == kNtuplePath,
           "自定义对手独立保存中文权重路径");
    search = opponent.config();
    mcts.eval = ai::EvalKind::Ntuple;
    mcts.weights_path = kNtuplePath;
    expect(is_legal(state, ai::decide_move(state, search)), "期望搜索 + n-tuple 返回合法着法");
    expect(is_legal(state, ai::decide_move(state, mcts)), "MCTS + n-tuple 返回合法着法");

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

void check_default_choice(const core::GameState& state) {
    // 省略档位与显式传默认档必须走出同一步（固定种子下完全可复现）。
    ai::set_random_seed(2026);
    const core::Move by_default = ai::decide_move(state);
    ai::set_random_seed(2026);
    const core::Move by_latest = ai::decide_move(state, ai::kDefaultLevel);
    expect(by_default == by_latest, "省略档位与显式传 kDefaultLevel 结果一致");
}

void check_custom_defaults() {
    for (const auto level : ai::kAllLevels) {
        const ai::Opponent preset(level);
        const auto defaults = ai::custom_defaults(preset.config().search);
        expect(preset.level() == level && &preset.config() == ai::level_preset(level),
               "预设对手沿用档位表");
        expect(defaults.mcts.playouts == preset.config().mcts.playouts &&
                   defaults.graph.max_nodes == preset.config().graph.max_nodes &&
                   defaults.expectiminimax.max_depth == preset.config().expectiminimax.max_depth,
               "自定义参数的初值来自对应预设");
    }
}

void check_immediate_win(const core::GameState& state) {
    // 除随机陪练外，所有预设都应抓住唯一的一步获胜机会。
    for (ai::Level level : ai::kAllLevels) {
        ai::set_random_seed(7);
        const core::Move move = ai::decide_move(state, level);
        expect(is_legal(state, move), std::string("档位返回合法着法：") + ai::level_name(level));
        if (level != ai::Level::Random) {
            expect(move == core::Move{{3, 3}, {4, 4}},
                   std::string("不会放弃一步获胜：") + ai::level_name(level));
        }
    }
}

void check_random_replay(const core::GameState& state) {
    // 随机档：同一种子重放必须得到同一步，证明档位分发接入了共享随机源。
    ai::set_random_seed(123);
    const core::Move first = ai::decide_move(state, ai::Level::Random);
    ai::set_random_seed(123);
    const core::Move second = ai::decide_move(state, ai::Level::Random);
    expect(first == second, "随机档在固定种子下可复现");
}

void check_layout_and_seeds(const core::GameState& state) {
    // 布阵固定；走子仍按“种子 + 局面”现构造，重设种子可重放。
    const auto layout = ai::decide_layout();
    expect(layout == ai::kDefaultLayout, "布阵使用固定排列");

    ai::set_random_seed(999);
    expect(ai::decide_layout() == layout, "布阵与种子无关");

    auto sorted_layout = layout;
    std::sort(sorted_layout.begin(), sorted_layout.end());
    const core::Board::Layout expected_layout{1, 2, 3, 4, 5, 6};
    expect(sorted_layout == expected_layout, "布阵是 1~6 的排列");

    ai::set_random_seed(777);
    const core::Move random_first = ai::decide_move(state, ai::Level::Random);
    const core::Move random_second = ai::decide_move(state, ai::Level::Random);
    expect(random_first == random_second, "随机档重复决策不漂移");

    const core::Move search_first = ai::decide_move(state, ai::Level::Search);
    const core::Move search_second = ai::decide_move(state, ai::Level::Search);
    expect(search_first == search_second, "期望搜索档的平局抽签不随调用次数漂移");

    ai::set_random_seed(777);
    expect(ai::decide_move(state, ai::Level::Random) == random_first, "重设种子后随机档结果一致");
    expect(ai::decide_move(state, ai::Level::Search) == search_first,
           "重设种子后期望搜索档结果一致");
}

void check_invalid_level(const core::GameState& state) {
    // 越界的档位值必须显式拒绝，而不是静默降级到某个档位。
    bool unknown_threw = false;
    try {
        [[maybe_unused]] const core::Move ignored =
            ai::decide_move(state, static_cast<ai::Level>(99));
    } catch (const std::invalid_argument&) {
        unknown_threw = true;
    }
    expect(unknown_threw, "未知档位被拒绝");
}

void check_invalid_phase() {
    // 各档位的阶段校验保持一致。
    for (const ai::Level level : ai::kAllLevels) {
        expect(rejects_bad_phase(level),
               std::string("档位拒绝非思考阶段：") + ai::level_name(level));
    }
}

}  // namespace

int main() {
    const test_support::TestDirectory sandbox;
    const auto state = make_state();

    write_test_weights();
    check_default_budgets();
    check_search_parameters();
    check_preset_metadata();
    check_strategy_names();
    check_custom_players(state);
    check_default_choice(state);
    check_custom_defaults();
    check_immediate_win(state);
    check_random_replay(state);
    check_layout_and_seeds(state);
    check_invalid_level(state);
    check_invalid_phase();
    return test_support::finish();
}
