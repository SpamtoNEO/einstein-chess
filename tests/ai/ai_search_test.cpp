/// @file tests/ai/ai_search_test.cpp
/// @brief AI 走子测试入口，检查战术选择、整局合法性与搜索取消。

#include <atomic>
#include <cmath>
#include <exception>
#include <optional>
#include <stdexcept>

#include "ai/ai.h"
#include "ai/ai_internal.h"
#include "ai/expectiminimax.h"
#include "ai/graph.h"
#include "ai/mcts.h"
#include "core/game.h"
#include "core/rules.h"
#include "core/validation.h"
#include "game_fixture.h"
#include "search_cases.h"
#include "test_support.h"

using search_cases::without_table;
using test_support::expect;
using test_support::make_thinking_state;
using test_support::put_piece;

namespace {

core::Move choose(const core::GameState& state, int depth) {
    auto config = without_table(ai::Level::Search);
    config.expectiminimax.max_depth = depth;
    return ai::decide_move(state, config);
}

void check_immediate_win() {
    // 立即获胜：红方 (3,3) 一步进 (4,4)。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {3, 3}, core::Side::Red, 1);
    put_piece(state, {0, 4}, core::Side::Blue, 1);
    put_piece(state, {1, 4}, core::Side::Blue, 2);
    const core::Move move = choose(state, 2);
    const core::Move expected{{3, 3}, {4, 4}};
    expect(move == expected, "立即获胜的着法被选中");
    expect(core::rules::check_move(state.rules_view(), move.from, move.to).empty(), "获胜着法合法");
}

void check_capture_last_piece() {
    // 吃光对方：红方吃掉蓝方最后一枚棋子。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {2, 2}, core::Side::Red, 1);
    put_piece(state, {3, 3}, core::Side::Blue, 1);
    const core::Move move = choose(state, 2);
    const core::Move expected{{2, 2}, {3, 3}};
    expect(move == expected, "吃光对方最后一枚棋子");
}

void check_stop_corner_threat() {
    // 阻止对方下一步获胜：蓝方 (1,1) 下一手可进 (0,0)，红方必须吃掉它。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {0, 0}, core::Side::Red, 1);
    put_piece(state, {1, 1}, core::Side::Blue, 1);
    const core::Move move = choose(state, 2);
    const core::Move expected{{0, 0}, {1, 1}};
    expect(move == expected, "挡住对方下一步获胜");
}

void check_friendly_capture() {
    // 送子：吃掉己方更靠前的 2 号，让 1 号直接进入 d1；竞速模型不扣"材料分"。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {2, 2}, core::Side::Red, 1);   // 红 1 号 d2
    put_piece(state, {3, 3}, core::Side::Red, 2);   // 红 2 号 d1
    put_piece(state, {2, 0}, core::Side::Blue, 1);  // 蓝 d2
    put_piece(state, {0, 2}, core::Side::Blue, 2);  // 蓝 d2
    const core::Move move = choose(state, 2);
    const core::Move expected{{2, 2}, {3, 3}};
    expect(move == expected, "可以吃己方棋子来改善竞速");
}

void check_score_tolerance() {
    // 两段相邻分差都在容差内，最低分与最高分的差距却已超出容差。
    constexpr double kGap = ai::detail::kMoveTieEpsilon;
    const double outside = std::nextafter(kGap, 1.0);
    expect(ai::detail::tied_score(0.0, kGap) && ai::detail::tied_score(-kGap, 0.0),
           "分差恰好等于容差时并列");
    expect(!ai::detail::tied_score(0.0, outside), "刚超过容差时不再并列");

    auto state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {2, 1}, core::Side::Red, 1);
    put_piece(state, {4, 3}, core::Side::Blue, 1);
    const ai::detail::ScoredMove low{{{2, 1}, {3, 2}}, 0.0};
    const ai::detail::ScoredMove middle{{{2, 1}, {2, 2}}, 0.75 * kGap};
    const ai::detail::ScoredMove high{{{2, 1}, {3, 1}}, 1.5 * kGap};
    expect(ai::detail::pick_best_move(state, {low, middle, high}) == middle.move &&
               ai::detail::pick_best_move(state, {middle, high, low}) == middle.move,
           "最高分和中间分并列，低分斜走不能入选，调整枚举顺序不改变优先级");

    bool rejected = false;
    try {
        [[maybe_unused]] const auto ignored =
            ai::detail::pick_best_move(state, {{low.move, std::nan("")}});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    expect(rejected, "评分为 NaN 时拒绝选步");
}

void check_progress_on_tie() {
    // 同分时优先推进：蓝 (3,3) d3、红 (4,0) d4，dice1；depth4 三个根着法
    // 都同分，但 (2,3)/(3,2) 不推进。先按走完距离过滤，再优先斜向。
    core::GameState state = make_thinking_state(core::Side::Blue, 1);
    put_piece(state, {3, 3}, core::Side::Blue, 1);
    put_piece(state, {4, 0}, core::Side::Red, 1);
    ai::set_random_seed(123);
    const core::Move move = choose(state, 4);
    expect(move.to.x == 2 && move.to.y == 2, "同分时先推进再斜向");
}

void check_nearest_pieces() {
    // 降级选子：掷 3 且只有 1、6 号，只能从这两个编号出发。
    core::GameState state = make_thinking_state(core::Side::Red, 3);
    put_piece(state, {0, 0}, core::Side::Red, 1);
    put_piece(state, {0, 1}, core::Side::Red, 6);
    put_piece(state, {4, 0}, core::Side::Blue, 1);
    put_piece(state, {0, 4}, core::Side::Blue, 2);
    const core::Move move = choose(state, 2);
    const int id = state.board.at(move.from).id;
    expect(id == 1 || id == 6, "只动降级选子范围内的棋子");
    expect(core::rules::check_move(state.rules_view(), move.from, move.to).empty(),
           "降级选子的着法合法");
}

void check_side_to_move() {
    // Botzone 会把 player1_side 固定为红方；AI 必须按 current_side 行棋。
    core::GameState state = make_thinking_state(core::Side::Blue, 1);
    state.player1_side = core::Side::Red;
    put_piece(state, {4, 4}, core::Side::Blue, 1);
    put_piece(state, {0, 4}, core::Side::Red, 1);
    put_piece(state, {0, 3}, core::Side::Red, 2);
    const core::Move move = choose(state, 2);
    const core::Pos blue_piece{4, 4};
    expect(move.from == blue_piece, "按 current_side 而非 player1_side 行棋");
    expect(core::rules::check_move(state.rules_view(), move.from, move.to).empty(),
           "蓝方着法在 current_side 下合法");
}

void check_repeatable_move() {
    // 固定种子 + 固定深度可复现。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {0, 0}, core::Side::Red, 1);
    put_piece(state, {0, 1}, core::Side::Red, 2);
    put_piece(state, {2, 2}, core::Side::Red, 6);
    put_piece(state, {4, 4}, core::Side::Blue, 1);
    put_piece(state, {4, 3}, core::Side::Blue, 2);
    put_piece(state, {2, 4}, core::Side::Blue, 6);
    ai::set_random_seed(2026);
    const core::Move first = choose(state, 3);
    ai::set_random_seed(2026);
    const core::Move second = choose(state, 3);
    expect(first == second, "固定种子与深度复现同一着法");
}

void check_mcts_leaf_value() {
    // 红方一步进角。期望搜索给早胜加分，同一局面从蓝方看则略低于零。
    auto state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {3, 3}, core::Side::Red, 1);
    put_piece(state, {0, 1}, core::Side::Blue, 1);
    expect(ai::detail::search_move_node(state, 1, core::Side::Red) > 1.0 &&
               ai::detail::search_move_node(state, 1, core::Side::Blue) < 0.0,
           "期望搜索保留早胜晚败的偏好");
    expect(ai::detail::mcts_leaf_value(state, 1, core::Side::Red) == 1.0 &&
               ai::detail::mcts_leaf_value(state, 1, core::Side::Blue) == 0.0,
           "MCTS 回传胜负时不累计越界的深度奖励");
}

void check_mcts_corner_threat() {
    // MCTS 固定配置可复现，并且不会放过对方的进角威胁。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {0, 0}, core::Side::Red, 1);
    put_piece(state, {1, 1}, core::Side::Blue, 1);
    put_piece(state, {4, 4}, core::Side::Blue, 2);
    auto config = without_table(ai::Level::Mcts);
    config.mcts.playouts = 400;
    config.mcts.leaf_search_depth = 1;
    ai::set_random_seed(2026);
    const core::Move first = ai::decide_move(state, config);
    ai::set_random_seed(2026);
    const core::Move second = ai::decide_move(state, config);
    expect(first == second, "MCTS 固定种子与配置复现同一着法");
    expect(first == core::Move{{0, 0}, {1, 1}}, "MCTS 吃掉对方进角威胁");
    expect(core::rules::check_move(state.rules_view(), first.from, first.to).empty(),
           "MCTS 着法合法");
}

void check_mcts_race_trap() {
    // 双方各剩一子，所有骰面都能走。斜走能赢竞速，却会输掉这盘棋。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {0, 0}, core::Side::Red, 1);
    put_piece(state, {3, 4}, core::Side::Blue, 1);
    auto config = without_table(ai::Level::Mcts);
    ai::set_random_seed(42);

    config.mcts.playouts = 1;
    const core::Move diagonal{{0, 0}, {1, 1}};
    expect(ai::decide_move(state, config) == diagonal, "MCTS 首次尝试竞速评分最高的走法");

    const core::Move move = ai::decide_move(state, without_table(ai::Level::Mcts));
    expect(move == core::Move{{0, 0}, {1, 0}} || move == core::Move{{0, 0}, {0, 1}},
           "MCTS 能重新探索竞速评分为零的两条必胜路线");
}

void check_mcts_avoids_capture() {
    // 蓝方走到 (2,0) 或 (2,1) 都会被红方直接吃掉。双方只剩一子，六个骰面等效。
    auto state = make_thinking_state(core::Side::Blue, 4);
    put_piece(state, {3, 1}, core::Side::Blue, 6);
    put_piece(state, {1, 0}, core::Side::Red, 1);
    const auto before = state;
    ai::set_random_seed(2026);
    const core::Move move = ai::decide_move(state, without_table(ai::Level::Mcts));
    expect(move == core::Move{{3, 1}, {3, 0}}, "MCTS 蓝方沿横向避开下一手被吃");
    expect(test_support::same_state(state, before), "MCTS 模拟结束后保留原局面和骰点");
}

void check_mcts_winning_reply() {
    // 双方各剩一子，骰点不影响可选走法。红方只有向右能保证取胜。
    auto state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {2, 0}, core::Side::Red, 1);
    put_piece(state, {3, 3}, core::Side::Blue, 1);
    auto config = without_table(ai::Level::Mcts);
    config.mcts.playouts = 30;
    ai::set_random_seed(42);
    const core::Move move = ai::decide_move(state, config);
    expect(move == core::Move{{2, 0}, {2, 1}}, "MCTS 模拟中双方优先走立即获胜的棋");
}

void check_only_move() {
    // 只有一个合法着法时直接返回（红方在 (4,3) 只能进 (4,4)）。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {4, 3}, core::Side::Red, 1);
    put_piece(state, {0, 4}, core::Side::Blue, 1);
    const core::Move move = choose(state, 1);
    const core::Move expected{{4, 3}, {4, 4}};
    expect(move == expected, "唯一合法着法直接返回");
}

void check_invalid_state() {
    // 非思考阶段拒绝；思考阶段但没有骰子则报告无路可走。
    core::GameState idle;
    bool phase_threw = false;
    try {
        [[maybe_unused]] const core::Move ignored = ai::decide_move(idle, ai::level_preset());
    } catch (const std::invalid_argument&) {
        phase_threw = true;
    }
    expect(phase_threw, "非思考阶段被拒绝");

    core::GameState no_dice = make_thinking_state(core::Side::Red, 1);
    no_dice.current_dice = std::nullopt;
    put_piece(no_dice, {0, 0}, core::Side::Red, 1);
    put_piece(no_dice, {4, 4}, core::Side::Blue, 1);
    bool no_move_threw = false;
    try {
        [[maybe_unused]] const core::Move ignored = ai::decide_move(no_dice, ai::level_preset());
    } catch (const std::invalid_argument&) {
        no_move_threw = true;
    }
    expect(no_move_threw, "缺骰子时报无路可走");
}

void check_complete_game() {
    // 整局对弈：双方都由搜索 AI 走子，所有决策必须通过 core 规则校验。
    // 骰序必须可复现，否则“200 手内分出胜负”会随运行漂移。
    core::Game game(2026);
    ai::set_random_seed(game.seed());
    game.prepare_new_game(core::Side::Red);
    game.submit_layout(core::Side::Red, {1, 2, 3, 4, 5, 6});
    game.submit_layout(core::Side::Blue, {1, 2, 3, 4, 5, 6});

    ai::PlayerConfig config;
    config.expectiminimax.max_depth = 2;
    bool okay = true;
    bool all_states_valid = true;
    int made_moves = 0;

    for (int ply = 0; ply < 200; ++ply) {
        const core::GameState& state = game.get_state();
        if (state.phase == core::Phase::GameOver) {
            break;
        }
        if (state.phase == core::Phase::ThrowingDice) {
            game.roll_dice();
            continue;
        }
        if (state.phase != core::Phase::Thinking) {
            okay = false;
            break;
        }

        try {
            const core::Move move = ai::decide_move(state, config);
            if (!core::rules::check_move(state.rules_view(), move.from, move.to).empty()) {
                okay = false;
                break;
            }
            game.make_move(move.from, move.to);
            ++made_moves;
            if (!core::validate_state(game.get_state()).empty()) {
                all_states_valid = false;
                break;
            }
        } catch (const std::exception&) {
            okay = false;
            break;
        }
    }

    const core::GameState& final_state = game.get_state();
    expect(okay, "整局对弈只产生合法着法");
    expect(all_states_valid, "每一步之后的局面都通过状态校验");
    expect(final_state.phase == core::Phase::GameOver, "两边都用期望搜索档时会在 200 手内分出胜负");
    if (final_state.phase == core::Phase::GameOver) {
        expect(final_state.winner == core::rules::check_winner(final_state.board),
               "终局记录的胜者与规则判定一致");
    }
    expect(made_moves >= 5, "整局至少走了若干步");
}

void check_graph_immediate_win() {
    // 有界图搜索：小预算下仍应找到立即获胜，并在固定种子下复现。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {3, 3}, core::Side::Red, 1);
    put_piece(state, {0, 4}, core::Side::Blue, 1);

    auto config = without_table(ai::Level::Graph);
    config.graph.max_nodes = 2000;
    ai::set_random_seed(2026);
    const core::Move first = ai::decide_move(state, config);
    ai::set_random_seed(2026);
    const core::Move second = ai::decide_move(state, config);
    expect(first == second, "有界图搜索固定种子与配置复现同一着法");
    expect(first == core::Move{{3, 3}, {4, 4}}, "有界图搜索找到立即获胜");
    expect(core::rules::check_move(state.rules_view(), first.from, first.to).empty(),
           "有界图搜索着法合法");
}

void check_graph_capture_last_piece() {
    // 红 1 斜走会吃掉红 3，蓝方下手就能吃光红方。竞速表却把这步也估为必胜。
    core::GameState state = make_thinking_state(core::Side::Red, 2);
    put_piece(state, {1, 1}, core::Side::Red, 1);
    put_piece(state, {2, 2}, core::Side::Red, 3);
    put_piece(state, {3, 2}, core::Side::Blue, 1);

    auto config = without_table(ai::Level::Graph);
    config.graph.max_nodes = 1;
    const core::Move win{{2, 2}, {3, 2}};
    expect(ai::decide_move(state, config) == win, "图搜索优先吃光对手，即使边界估值同分");
}

void check_graph_shared_boundary() {
    // 三步的竞速分都为必胜，但斜走会被蓝 1 吃光。掷出 1 走蓝 1，掷出 2～6 都走蓝 2。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {2, 2}, core::Side::Red, 1);
    put_piece(state, {4, 4}, core::Side::Blue, 1);
    put_piece(state, {4, 0}, core::Side::Blue, 2);

    auto config = without_table(ai::Level::Graph);
    config.graph.max_nodes = 1;
    const core::Move diagonal{{2, 2}, {3, 3}};
    expect(ai::decide_move(state, config) == diagonal, "只看竞速分时图搜索优先斜走");

    // 根节点、下和右各两组、斜走后的第一组。若每个骰面都占一个名额，就搜不到蓝 1。
    config.graph.max_nodes = 1 + 2 * 2 + 1;
    expect(ai::decide_move(state, config) != diagonal, "共用边界分时仍保留搜到的吃子回应");
}

void check_graph_dice_weights() {
    // 向下只怕蓝 1，向右和斜走只怕蓝 2。两组若各算一半，三步同分就会误选斜走。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {2, 2}, core::Side::Red, 1);
    put_piece(state, {4, 2}, core::Side::Blue, 1);
    put_piece(state, {3, 4}, core::Side::Blue, 2);

    auto config = without_table(ai::Level::Graph);
    config.graph.max_nodes = 1 + 3 * 2;
    expect(ai::decide_move(state, config) == core::Move{{2, 2}, {3, 2}},
           "图搜索按骰面概率加权，避开五个骰面都能走的蓝 2");
}

void check_graph_forced_reply() {
    // 蓝 6 先吃红 1，剩下的红 6 无论骰点都只能走到 (4,2)，蓝方再吃即胜。
    core::GameState state = make_thinking_state(core::Side::Blue, 4);
    put_piece(state, {4, 4}, core::Side::Blue, 6);
    put_piece(state, {4, 3}, core::Side::Red, 1);
    put_piece(state, {4, 1}, core::Side::Red, 6);

    const core::Move move = ai::decide_move(state, without_table(ai::Level::Graph));
    expect(move == core::Move{{4, 4}, {4, 3}}, "图搜索识别蓝方连续吃子的必胜路线");
}

void check_cancellation() {
    core::Game game(2026);
    game.prepare_new_game(core::Side::Red);
    game.submit_layout(core::Side::Red, ai::kDefaultLayout);
    game.submit_layout(core::Side::Blue, ai::kDefaultLayout);
    game.roll_dice();
    const auto& state = game.get_state();
    const std::atomic_bool stop{true};
    const auto cancelled = [](auto search) {
        try {
            search();
        } catch (const ai::SearchCancelled&) {
            return true;
        }
        return false;
    };

    // 直接调用各搜索入口，避免只测到 decide_move 在分发前的检查。
    auto forced = make_thinking_state(core::Side::Red, 1);
    put_piece(forced, {4, 1}, core::Side::Red, 1);
    put_piece(forced, {1, 4}, core::Side::Blue, 1);
    expect(cancelled([&] {
               [[maybe_unused]] const auto ignored = ai::detail::choose_expectiminimax(
                   forced, ai::ExpectiminimaxConfig{}, nullptr, {}, nullptr, &stop);
           }),
           "期望搜索只有一手可走时也响应取消");
    expect(cancelled([&] {
               [[maybe_unused]] const auto ignored =
                   ai::detail::choose_mcts(forced, {}, nullptr, {}, &stop);
           }),
           "MCTS 只有一手可走时也响应取消");
    expect(cancelled([&] {
               [[maybe_unused]] const auto ignored =
                   ai::detail::choose_graph(forced, {}, nullptr, {}, &stop);
           }),
           "图搜索只有一手可走时也响应取消");
    expect(cancelled([&] {
               [[maybe_unused]] const auto ignored = ai::detail::choose_expectiminimax(
                   state, ai::ExpectiminimaxConfig{}, nullptr, {}, nullptr, &stop);
           }),
           "取消期望搜索时不交付保底走法");
    expect(cancelled([&] {
               [[maybe_unused]] const auto ignored =
                   ai::detail::choose_mcts(state, {}, nullptr, {}, &stop);
           }),
           "MCTS 在模拟之间检查取消请求");
    expect(cancelled([&] {
               [[maybe_unused]] const auto ignored =
                   ai::detail::mcts_leaf_value(state, 4, state.current_side, nullptr, {}, &stop);
           }),
           "MCTS 的叶节点补搜也能取消");
    expect(cancelled([&] {
               [[maybe_unused]] const auto ignored =
                   ai::detail::choose_graph(state, {}, nullptr, {}, &stop);
           }),
           "建图时能取消");
    expect(cancelled([&] {
               [[maybe_unused]] const auto ignored =
                   ai::decide_move(state, ai::level_preset(ai::Level::Random), nullptr, &stop);
           }),
           "已经取消的任务不进入算法分发");

    const std::atomic_bool active{false};
    for (const auto& preset : ai::kLevelPresets) {
        expect(ai::decide_move(state, preset.config, nullptr, &active) ==
                   ai::decide_move(state, preset.config),
               "未取消时各档位与同步调用选步一致");
    }
}

}  // namespace

int main() {
    check_immediate_win();
    check_capture_last_piece();
    check_stop_corner_threat();
    search_cases::check_race_evaluation();
    check_friendly_capture();
    check_score_tolerance();
    check_progress_on_tie();
    check_nearest_pieces();
    check_side_to_move();
    check_repeatable_move();
    check_mcts_leaf_value();
    check_mcts_corner_threat();
    check_mcts_race_trap();
    check_mcts_avoids_capture();
    check_mcts_winning_reply();
    check_only_move();
    check_invalid_state();
    check_complete_game();
    search_cases::check_ntuple_weights();
    check_graph_immediate_win();
    check_graph_capture_last_piece();
    check_graph_shared_boundary();
    check_graph_dice_weights();
    check_graph_forced_reply();
    search_cases::check_expectiminimax();
    check_cancellation();
    return test_support::finish();
}
