/// @file tests/core/game_seed_test.cpp
/// @brief 锁定对局侧的种子语义：同种子骰序一致、异种子不同、已掷次数递增。
///
/// 骰子是对局侧唯一的随机源；AI 的随机源由 ai::set_random_seed 单独播种。
/// 这里只测对局对象自身，不经过存档或界面，避免确定性被别处的转换掩盖。

#include <cstdint>
#include <stdexcept>
#include <vector>

#include "core/game.h"
#include "core/rules.h"
#include "test_support.h"

using test_support::expect;

namespace {

/// @brief 布好阵，返回处于掷骰阶段的对局。
/// @param seed 骰子随机源的种子
[[nodiscard]] core::Game make_ready_game(std::uint32_t seed) {
    core::Game game(seed);
    game.prepare_new_game(core::Side::Red);
    const core::Board::Layout layout{1, 2, 3, 4, 5, 6};
    game.submit_layout(core::Side::Red, layout);
    game.submit_layout(core::Side::Blue, layout);
    return game;
}

/// @brief 连续掷 rolls 次，每掷一次走一步棋把阶段送回掷骰阶段。
/// @return 点数序列；对局提前结束时长度会小于 rolls
[[nodiscard]] std::vector<int> roll_sequence(std::uint32_t seed, int rolls) {
    core::Game game = make_ready_game(seed);
    std::vector<int> dice;
    for (int i = 0; i < rolls; ++i) {
        if (game.get_state().phase != core::Phase::ThrowingDice) {
            break;
        }
        game.roll_dice();
        dice.push_back(*game.get_state().current_dice);
        const core::rules::LegalMoveList moves =
            core::rules::collect_legal_moves(game.get_state().rules_view());
        if (moves.empty()) {
            break;
        }
        game.make_move(moves[0].from, moves[0].to);
    }
    return dice;
}

void check_seed_replay() {
    const std::vector<int> first = roll_sequence(42, 6);
    const std::vector<int> again = roll_sequence(42, 6);
    expect(first.size() == 6, "六次掷骰都完成");
    expect(first == again, "同一种子的骰序一致");

    bool any_diff = false;
    for (std::uint32_t seed = 43; seed < 48; ++seed) {
        if (roll_sequence(seed, 6) != first) {
            any_diff = true;
            break;
        }
    }
    expect(any_diff, "不同种子得到不同骰序");
}

void check_roll_count_and_reset() {
    core::Game fresh(42);
    expect(fresh.seed() == 42, "seed() 返回构造时传入的种子");
    expect(fresh.roll_count() == 0, "新局尚未掷骰");

    core::Game counted = make_ready_game(7);
    counted.roll_dice();
    expect(counted.roll_count() == 1, "掷一次后计数为 1");
    const core::rules::LegalMoveList moves =
        core::rules::collect_legal_moves(counted.get_state().rules_view());
    if (!moves.empty()) {
        counted.make_move(moves[0].from, moves[0].to);
        counted.roll_dice();
        expect(counted.roll_count() == 2, "再掷一次后计数为 2");
    }

    // 新局必须从种子起点重放，不能沿用上一局已经消耗的随机流。
    counted.prepare_new_game(core::Side::Blue);
    expect(counted.roll_count() == 0, "开始新局后已掷次数回到 0");
    expect(counted.rng_state().rolls == 0, "开始新局后随机状态从种子起点开始");
    counted.submit_layout(core::Side::Red, {1, 2, 3, 4, 5, 6});
    counted.submit_layout(core::Side::Blue, {1, 2, 3, 4, 5, 6});
    counted.roll_dice();
    const int after_reset = *counted.get_state().current_dice;
    core::Game reference = make_ready_game(7);
    reference.roll_dice();
    expect(after_reset == *reference.get_state().current_dice,
           "开始新局后的第一掷与同种子新局一致");
}

void check_roll_limit() {
    auto game = make_ready_game(42);
    game.restore_rng_state({42, core::kMaxRollCount - 1});
    game.roll_dice();
    expect(game.roll_count() == core::kMaxRollCount, "允许掷到次数上限");
    const auto moves = core::rules::collect_legal_moves(game.get_state().rules_view());
    game.make_move(moves[0].from, moves[0].to);
    try {
        game.roll_dice();
        expect(false, "达到次数上限后不能再次掷骰");
    } catch (const std::logic_error&) {
        expect(game.get_state().phase == core::Phase::ThrowingDice &&
                   !game.get_state().current_dice && game.roll_count() == core::kMaxRollCount,
               "拒绝掷骰时保留原阶段和掷骰次数");
    }
}

void check_restore_rng() {
    // 读档等价：先掷三次记下随机流，再在另一局里还原，下一掷必须与原来相同。
    core::Game original = make_ready_game(2026);
    for (int i = 0; i < 3; ++i) {
        original.roll_dice();
        const core::rules::LegalMoveList played =
            core::rules::collect_legal_moves(original.get_state().rules_view());
        if (played.empty()) {
            break;
        }
        original.make_move(played[0].from, played[0].to);
    }
    const core::RngState snapshot = original.rng_state();
    const std::uint64_t rolls_before = original.roll_count();
    original.roll_dice();
    const int expected = *original.get_state().current_dice;

    core::Game restored = make_ready_game(999);
    restored.restore_rng_state(snapshot);
    expect(restored.roll_count() == rolls_before, "还原后已掷次数一致");
    restored.roll_dice();
    expect(restored.get_state().current_dice && *restored.get_state().current_dice == expected,
           "还原随机流后下一掷与原来一致");
}

}  // namespace

int main() {
    check_seed_replay();
    check_roll_count_and_reset();
    check_restore_rng();
    check_roll_limit();
    return test_support::finish();
}
