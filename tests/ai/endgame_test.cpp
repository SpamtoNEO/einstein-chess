/// @file tests/ai/endgame_test.cpp
/// @brief 独立用规则层穷举小残局，检查四子表的视角、掷骰时机和三种搜索的接入。

#include "ai/endgame.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

#include "ai/ai.h"
#include "core/dice.h"
#include "core/game.h"
#include "core/rules.h"
#include "game_fixture.h"
#include "test_directory.h"
#include "test_support.h"

namespace {

using core::Side;
using test_support::expect;
using test_support::make_thinking_state;
using test_support::put_piece;
namespace endgame = ai::detail::endgame;

// 只用在距终点很近的局面。逐个骰点走完所有分支，不用生成器的棋子编码和对称变换。
double solve(core::GameState state) {
    const Side mover = state.current_side;
    state.phase = core::Phase::Thinking;
    double sum = 0;
    for (int face = 1; face <= core::kDiceFaceCount; ++face) {
        state.current_dice = face;
        double best = 0;
        for (auto move : core::rules::collect_legal_moves(state.rules_view())) {
            const auto child = core::apply_move_and_settle(state, move.from, move.to);
            const double value =
                child.winner == Side::None ? 1.0 - solve(child) : double(child.winner == mover);
            best = std::max(best, value);
        }
        sum += best;
    }
    return sum / core::kDiceFaceCount;
}

void check_values() {
    const auto& table = endgame::table();
    for (Side mover : {Side::Red, Side::Blue}) {
        auto state = make_thinking_state(mover, 1);
        state.phase = core::Phase::ThrowingDice;
        state.current_dice.reset();
        put_piece(state, {3, 4}, Side::Red, 6);
        put_piece(state, {2, 4}, Side::Red, 2);
        put_piece(state, {0, 2}, Side::Blue, 5);
        for (bool balanced : {true, false}) {
            if (balanced) {
                put_piece(state, {0, 1}, Side::Blue, 1);
            } else {
                state.board.at({0, 1}) = {};
                put_piece(state, {4, 2}, Side::Red, 4);
            }
            const double answer = solve(state);
            expect(std::abs(table.win_rate(state, mover) - answer) < 1e-12,
                   "双方各两子和三对一的掷骰前胜率符合穷举结果");
            expect(std::abs(table.win_rate(state, core::opposite_side(mover)) + answer - 1) < 1e-12,
                   "对方视角取互补概率");
        }
    }
}

void check_searches() {
    // 已掷骰的二子局面，红方只有向右能保证取胜。
    auto two = make_thinking_state(Side::Red, 1);
    put_piece(two, {2, 0}, Side::Red, 6);
    put_piece(two, {3, 3}, Side::Blue, 2);

    // 红 2 落到任一目标格都只剩四子。向下吃自己，向右或右下吃对手。
    auto five = make_thinking_state(Side::Red, 2);
    put_piece(five, {2, 2}, Side::Red, 2);
    put_piece(five, {3, 2}, Side::Red, 3);
    put_piece(five, {2, 3}, Side::Blue, 1);
    put_piece(five, {3, 3}, Side::Blue, 5);
    put_piece(five, {1, 0}, Side::Blue, 6);
    const auto before = five;
    const endgame::Probe probe(five.board);
    expect(!probe.covered(), "五子局面仍需搜索");
    for (auto move : core::rules::collect_legal_moves(five.rules_view())) {
        expect(probe.after(five.board, move).covered(), "吃子和自吃都进入表内");
    }
    expect(!probe.covered(), "探索不同分支不改变父节点的计数");

    ai::set_random_seed(42);
    for (auto level : {ai::Level::Search, ai::Level::Mcts, ai::Level::Graph}) {
        auto config = *ai::level_preset(level);
        expect(config.use_endgame_table, "桌面搜索档默认使用四子表");
        config.expectiminimax.max_depth = 1;
        config.mcts.playouts = 1;
        config.graph.max_nodes = 1;
        expect(ai::decide_move(two, config) == core::Move{{2, 0}, {2, 1}},
               "表内直接选步，不受搜索预算限制");
        config.mcts.playouts = 200;
        expect(ai::decide_move(five, config) == core::Move{{2, 2}, {2, 3}},
               "五子进入四子时从正确视角比较走法");
        expect(test_support::same_state(five, before), "查表保留原局面和骰点");
    }

    bool rejected = false;
    try {
        [[maybe_unused]] const double ignored = endgame::table().win_rate(two, two.current_side);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    expect(rejected, "不能把已知骰点的局面当成掷骰前的局面");
}

bool load_fails(const char* path) {
    try {
        [[maybe_unused]] const endgame::Table ignored = endgame::load(path);
        return false;
    } catch (const std::runtime_error&) {
        return true;
    }
}

}  // namespace

int main() {
    const test_support::TestDirectory sandbox;
    expect(load_fails("absent.bin"), "文件缺失时报错");
    std::ofstream("short.bin", std::ios::binary) << "incomplete";
    expect(load_fails("short.bin"), "文件截断时报错");
    check_values();
    check_searches();
    return test_support::finish();
}
