/// @file tests/ai/ai_level_test.cpp
/// @brief 检查预设和自定义配置、选步分发与随机种子复现。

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

constexpr const char* kNtuplePath = "测试 权重.bin";

// 红方 1 号在 (3,3)，可以斜进 (4,4) 一步获胜；随机档在该局面也有多个候选。
core::GameState make_state() {
    auto state = test_support::make_thinking_state(core::Side::Red, 1);
    test_support::put_piece(state, {3, 3}, core::Side::Red, 1);
    test_support::put_piece(state, {0, 4}, core::Side::Blue, 1);
    test_support::put_piece(state, {1, 4}, core::Side::Blue, 2);
    return state;
}

bool is_legal(const core::GameState& state, const core::Move& move) {
    return core::rules::check_move(state.rules_view(), move.from, move.to).empty();
}

bool rejects_bad_phase(const ai::PlayerConfig& config) {
    core::GameState idle;
    try {
        [[maybe_unused]] const auto ignored = ai::decide_move(idle, config);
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
    expect(ai::kDefaultLevel == ai::Level::Search, "默认档指向期望搜索档");
    const auto& online = ai::kBotzoneConfig.expectiminimax;
    expect(ai::kBotzoneConfig.search == ai::SearchKind::Expectiminimax &&
               online.time_budget_ms == 800 && online.min_depth == 4 && online.max_depth == 0 &&
               online.node_budget == 0,
           "Botzone 从第四层起搜，只设时间预算");
    const auto& desktop_search = ai::level_preset().expectiminimax;
    expect(desktop_search.max_depth == 5 && !desktop_search.has_budget(),
           "游戏搜索档固定五层，不受机器速度影响");
    expect(ai::is_valid_player_config(ai::kBotzoneConfig), "Botzone 配置是合法组合");
    expect(ai::kBotzoneConfig.endgame_enabled(), "Botzone 搜索启用四子表");
    expect(ai::PlayerConfig{}.use_endgame_table, "默认配置开启四子表");
    for (auto kind : {ai::SearchKind::Random, ai::SearchKind::Greedy, ai::SearchKind::Defense}) {
        expect(!ai::PlayerConfig{kind}.endgame_enabled(), "基线策略不查四子表");
    }
}

void check_search_parameters() {
    auto config = ai::kLevelPresets[0].config;
    config.search = ai::SearchKind::Mcts;
    config.mcts = ai::MctsConfig{};
    expect(ai::is_valid_player_config(config), "默认 MCTS 参数合法");
    config.mcts.playouts = 0;
    expect(!ai::is_valid_player_config(config), "playouts 为 0 的组合被拒绝");
    config.mcts.playouts = ai::kMaxMctsPlayouts;
    expect(ai::is_valid_player_config(config), "允许恰好达到模拟次数上限");
    ++config.mcts.playouts;
    expect(!ai::is_valid_player_config(config), "拒绝超过上限的模拟次数");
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
    config.graph.max_nodes = ai::kMaxGraphNodes;
    expect(ai::is_valid_player_config(config), "允许恰好达到图节点上限");
    ++config.graph.max_nodes;
    expect(!ai::is_valid_player_config(config), "拒绝超过上限的图节点数");
}

std::string uppercase(std::string_view token) {
    std::string upper(token);
    for (char& ch : upper) {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return upper;
}

void check_preset_metadata() {
    for (std::size_t i = 0; i < ai::kLevelPresets.size(); ++i) {
        const auto& info = ai::kLevelPresets[i];
        expect(ai::is_valid_player_config(info.config), "预设组合合法");
        expect(info.config.expectiminimax.time_budget_ms == 0,
               "界面档位不设时间预算，避免机器负载影响走法");
        expect(!info.hint.empty() &&
                   info.description().find(ai::player_name(info.config)) != std::string::npos,
               "预设说明同时给出走棋特点和实际算法");
        expect(&ai::level_preset(info.level) == &info.config, "按标识查到对应预设");
        expect(ai::opponent_name(info.config) == info.name, "对局按参数显示预设名");
        expect(!info.token.empty(), "档位 token 非空");
        expect(!info.name.empty(), "档位展示名非空");
        expect(ai::parse_level_token(info.token) == info.level, "token 可以解析回档位");

        expect(ai::parse_level_token(uppercase(info.token)) == info.level,
               "token 解析不区分大小写");

        for (std::size_t j = 0; j < i; ++j) {
            expect(info.token != ai::kLevelPresets[j].token, "档位 token 互不重复");
        }
    }
    expect(!ai::parse_level_token("").has_value(), "空 token 不能解析成档位");
    expect(!ai::parse_level_token("unknown").has_value(), "未知 token 不能解析成档位");
}

void check_strategy_names() {
    // 预设名面向玩家，校验实际算法，计算预算可独立调整。
    const auto uses_search = [](ai::Level level, ai::SearchKind kind) {
        return ai::level_preset(level).search == kind;
    };
    expect(uses_search(ai::Level::Search, ai::SearchKind::Expectiminimax),
           "期望搜索档使用期望搜索");
    expect(uses_search(ai::Level::Mcts, ai::SearchKind::Mcts), "蒙特卡洛档使用 MCTS");
    expect(uses_search(ai::Level::Graph, ai::SearchKind::Graph), "图搜索档使用图搜索");
    expect(uses_search(ai::Level::Random, ai::SearchKind::Random), "随机档使用随机走子");
    expect(uses_search(ai::Level::Greedy, ai::SearchKind::Greedy), "只看一步使用贪婪策略");

    for (const auto kind : ai::kSearchKinds) {
        const auto token = ai::search_token(kind);
        expect(ai::parse_search_token(token) == kind &&
                   ai::parse_search_token(uppercase(token)) == kind,
               "所有搜索算法都能从原标记和大写标记解析回来");
    }
    for (const auto kind : ai::kEvalKinds) {
        const auto token = ai::eval_token(kind);
        expect(
            ai::parse_eval_token(token) == kind && ai::parse_eval_token(uppercase(token)) == kind,
            "所有评估函数都能从原标记和大写标记解析回来");
    }
    expect(!ai::parse_search_token("unknown") && !ai::parse_eval_token(""),
           "拒绝未知搜索算法和空评估标记");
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
    ai::prepare_opponent(search);
    mcts.eval = ai::EvalKind::Ntuple;
    mcts.weights_path = kNtuplePath;
    expect(is_legal(state, ai::decide_move(state, search)), "期望搜索 + n-tuple 返回合法着法");
    expect(is_legal(state, ai::decide_move(state, mcts)), "MCTS + n-tuple 返回合法着法");

    ai::PlayerConfig illegal;
    illegal.search = ai::SearchKind::Random;
    illegal.eval = ai::EvalKind::Ntuple;
    bool illegal_threw = false;
    try {
        [[maybe_unused]] const auto ignored = ai::decide_move(state, illegal);
    } catch (const std::invalid_argument&) {
        illegal_threw = true;
    }
    expect(illegal_threw, "随机档与 n-tuple 的组合被拒绝");
}

void check_custom_defaults() {
    expect(&ai::level_preset() == &ai::level_preset(ai::kDefaultLevel), "默认选择使用默认预设");
    for (const auto& preset : ai::kLevelPresets) {
        const auto config = ai::custom_defaults(preset.config.search);
        expect(ai::same_strategy(config, preset.config), "自定义初值来自对应预设");
        expect(ai::opponent_name(config) == preset.name, "相同参数从两个入口获得同一名称");
    }

    auto mcts = ai::level_preset(ai::Level::Mcts);
    const auto name = ai::opponent_name(mcts);
    mcts.graph.max_nodes = 123;
    expect(ai::opponent_name(mcts) == name, "其他算法的参数不改变对手名称");
    mcts.mcts.exploration += 0.1;
    expect(ai::opponent_name(mcts) != name, "只改探索系数也能区分预设");
    mcts = ai::level_preset(ai::Level::Mcts);
    mcts.use_endgame_table = !mcts.use_endgame_table;
    expect(ai::opponent_name(mcts) != name, "只改四子表开关也能区分预设");
    expect(ai::opponent_name(ai::level_preset(ai::Level::Mcts)) == name, "修改配置副本不改变预设");
}

void check_immediate_win(const core::GameState& state) {
    // 除随机陪练外，所有预设都应抓住唯一的一步获胜机会。
    for (const auto& preset : ai::kLevelPresets) {
        ai::set_random_seed(7);
        const auto move = ai::decide_move(state, preset.config);
        expect(is_legal(state, move), "档位返回合法着法：" + std::string(preset.name));
        if (preset.config.search != ai::SearchKind::Random) {
            expect(move == core::Move{{3, 3}, {4, 4}},
                   "不会放弃一步获胜：" + std::string(preset.name));
        }
    }
}

void check_random_replay(const core::GameState& state) {
    // 随机档：同一种子重放必须得到同一步，证明档位分发接入了共享随机源。
    const auto& random = ai::level_preset(ai::Level::Random);
    ai::set_random_seed(123);
    const auto first = ai::decide_move(state, random);
    ai::set_random_seed(123);
    const auto second = ai::decide_move(state, random);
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

    const auto& random = ai::level_preset(ai::Level::Random);
    const auto& search = ai::level_preset(ai::Level::Search);
    ai::set_random_seed(777);
    const auto random_first = ai::decide_move(state, random);
    const auto random_second = ai::decide_move(state, random);
    expect(random_first == random_second, "随机档重复决策不漂移");

    const auto search_first = ai::decide_move(state, search);
    const auto search_second = ai::decide_move(state, search);
    expect(search_first == search_second, "期望搜索档的平局抽签不随调用次数漂移");

    ai::set_random_seed(777);
    expect(ai::decide_move(state, random) == random_first, "重设种子后随机档结果一致");
    expect(ai::decide_move(state, search) == search_first, "重设种子后期望搜索档结果一致");
}

void check_invalid_level() {
    // 越界的档位值必须显式拒绝，而不是静默降级到某个档位。
    bool unknown_threw = false;
    try {
        [[maybe_unused]] const auto& ignored = ai::level_preset(static_cast<ai::Level>(99));
    } catch (const std::invalid_argument&) {
        unknown_threw = true;
    }
    expect(unknown_threw, "未知档位被拒绝");
}

void check_invalid_phase() {
    // 各档位的阶段校验保持一致。
    for (const auto& preset : ai::kLevelPresets) {
        expect(rejects_bad_phase(preset.config), "档位拒绝非思考阶段：" + std::string(preset.name));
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
    check_custom_defaults();
    check_immediate_win(state);
    check_random_replay(state);
    check_layout_and_seeds(state);
    check_invalid_level();
    check_invalid_phase();
    return test_support::finish();
}
