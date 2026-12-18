/// @file tests/ai/ai_baseline_test.cpp
/// @brief 一层基线策略（贪婪、防守）的行为测试。

#include <cstdio>
#include <exception>
#include <string>

#include "ai/baseline.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "game_fixture.h"
#include "test_support.h"

using test_support::expect;

namespace {

bool is_legal(const core::GameState& state, const core::Move& move) {
    return core::rules::check_move(state.rules_view(), move.from, move.to).empty();
}

/// @brief 红 1 在 (3,3)，三个前向格里有一个是目标角 (4,4)；蓝两子在远端不构成威胁。
core::GameState win_in_one() {
    core::GameState state = test_support::make_thinking_state(core::Side::Red, 1);
    test_support::put_piece(state, {3, 3}, core::Side::Red, 1);
    test_support::put_piece(state, {0, 4}, core::Side::Blue, 1);
    test_support::put_piece(state, {1, 4}, core::Side::Blue, 2);
    return state;
}

/// @brief 红 2 在 (0,0)，蓝 1 在 (1,1)：蓝下一手任意骰面都能进角，红必须先吃掉它。
core::GameState must_capture() {
    core::GameState state = test_support::make_thinking_state(core::Side::Red, 2);
    test_support::put_piece(state, {0, 0}, core::Side::Red, 2);
    test_support::put_piece(state, {1, 1}, core::Side::Blue, 1);
    return state;
}

void expect_legal_and_deterministic(const core::GameState& state,
                                    core::Move (*choose)(const core::GameState&),
                                    const char* name) {
    const core::Move first = choose(state);
    expect(is_legal(state, first), std::string(name) +
                                       " 返回的着法不在合法着法里: " + std::to_string(first.to.x) +
                                       "," + std::to_string(first.to.y));
    const core::Move second = choose(state);
    expect(first.from.x == second.from.x && first.from.y == second.from.y &&
               first.to.x == second.to.x && first.to.y == second.to.y,
           std::string(name) + " 对同一局面给出了不同着法");
}

}  // namespace

int main() {
    try {
        const core::GameState win = win_in_one();
        const core::GameState capture = must_capture();

        expect_legal_and_deterministic(win, ai::detail::choose_greedy_move, "贪婪");
        expect_legal_and_deterministic(capture, ai::detail::choose_greedy_move, "贪婪");
        expect_legal_and_deterministic(win, ai::detail::choose_defense_move, "防守");
        expect_legal_and_deterministic(capture, ai::detail::choose_defense_move, "防守");
        expect_legal_and_deterministic(win, ai::detail::choose_random_move, "随机");

        // 一步能进角时两者都该走进去。
        const core::Move greedy_win = ai::detail::choose_greedy_move(win);
        expect(greedy_win.to.x == 4 && greedy_win.to.y == 4, "贪婪没有选择一步进角");
        const core::Move defense_win = ai::detail::choose_defense_move(win);
        expect(defense_win.to.x == 4 && defense_win.to.y == 4, "防守没有选择一步进角");

        // 对手下一手必胜时，防守必须吃掉那个子。
        const core::Move defense_capture = ai::detail::choose_defense_move(capture);
        expect(defense_capture.to.x == 1 && defense_capture.to.y == 1, "防守没有吃掉即将进角的子");

        // 没有合法着法时三个档位都抛异常，不能悄悄返回一个非法 Move。
        const core::GameState stranded = test_support::make_thinking_state(core::Side::Blue, 1);
        const auto expect_throws = [&stranded](core::Move (*choose)(const core::GameState&),
                                               const char* name) {
            bool threw = false;
            try {
                [[maybe_unused]] const core::Move ignored = choose(stranded);
            } catch (const std::invalid_argument&) {
                threw = true;
            }
            expect(threw, std::string(name) + " 在没有合法着法时没有抛异常");
        };
        expect_throws(ai::detail::choose_greedy_move, "贪婪");
        expect_throws(ai::detail::choose_defense_move, "防守");
        expect_throws(ai::detail::choose_random_move, "随机");

        return test_support::finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "ai_baseline: %s\n", error.what());
        return 1;
    }
}
