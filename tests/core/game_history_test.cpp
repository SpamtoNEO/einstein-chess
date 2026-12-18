/// @file tests/core/game_history_test.cpp
/// @brief 从正常开局和中途快照重演，验证走子记录与骰序。

#include <optional>
#include <stdexcept>
#include <vector>

#include "core/game.h"
#include "core/rules.h"
#include "game_fixture.h"
#include "test_support.h"

using test_support::expect;
using test_support::same_state;

namespace {

bool rejected(const core::GameSnapshot& start, const std::vector<core::MoveRecord>& moves,
              std::optional<int> pending = {}) {
    try {
        [[maybe_unused]] const auto ignored = core::Game::replay(start, moves, pending);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void play_one(core::Game& game) {
    game.roll_dice();
    const auto moves = core::rules::collect_legal_moves(game.get_state().rules_view());
    game.make_move(moves[0].from, moves[0].to);
}

void check_replay() {
    core::Game game(123);
    game.prepare_new_game(core::Side::Blue);
    game.submit_layout(core::Side::Red, {1, 2, 3, 4, 5, 6});
    game.submit_layout(core::Side::Blue, {6, 5, 4, 3, 2, 1});
    const auto initial = game.get_state();
    for (int i = 0; i < 3; ++i) {
        play_one(game);
    }
    expect(same_state(game.start().state, initial) && game.history().size() == 3,
           "记录从布阵完成开始");
    auto resumed = core::Game::replay(game.start(), game.history());
    expect(same_state(game.get_state(), resumed.get_state()) && resumed.roll_count() == 3,
           "走完一手后能还原局面和骰序");
    game.roll_dice();
    auto pending = core::Game::replay(game.start(), game.history(), game.pending_dice());
    expect(same_state(pending.get_state(), game.get_state()) && pending.roll_count() == 4 &&
               pending.history().size() == 3,
           "掷骰未走时只推进骰序");
    resumed.roll_dice();
    expect(resumed.pending_dice() == game.pending_dice(), "续玩与实战的下一掷相同");
    expect(rejected(game.start(), game.history(), *game.pending_dice() % 6 + 1),
           "拒绝伪造的待用骰点");
    auto broken = game.history();
    broken.front().dice = broken.front().dice % 6 + 1;
    expect(rejected(game.start(), broken), "逐手核对骰点");
    broken = game.history();
    broken.back().move.to = broken.back().move.from;
    expect(rejected(game.start(), broken), "逐手检查走法");
    game.prepare_new_game(core::Side::Red);
    expect(game.history().empty() && !game.pending_dice(), "新局清空记录和骰点");
}

void check_snapshot() {
    auto state = test_support::make_thinking_state(core::Side::Red, 1);
    state.board.at({0, 0}) = {core::Side::Red, 1};
    state.board.at({0, 1}) = {core::Side::Red, 2};
    state.board.at({4, 4}) = {core::Side::Blue, 1};
    const core::GameSnapshot start{state, {42, 7}};
    auto game = core::Game::replay(start);
    expect(!game.pending_dice() && game.get_state().current_dice == 1,
           "快照已有骰点时不再存第二份");
    expect(rejected(start, {}, 1), "拒绝重复的待用骰点");
    try {
        game.make_move({0, 0}, {4, 4});
        expect(false, "非法走法应被拒绝");
    } catch (const std::invalid_argument&) {
        expect(game.history().empty() && same_state(game.get_state(), state),
               "失败的走法不改变局面和记录");
    }
    game.make_move({0, 0}, {0, 1});
    const auto& first = game.history().front();
    expect(first.dice == 1 && first.piece.id == 1 && first.captured.side == core::Side::Red &&
               first.captured.id == 2,
           "从走子前的局面取得自吃记录");
    auto restored = core::Game::replay(start, {{1, {{0, 0}, {0, 1}}}});
    expect(restored.roll_count() == 7 && restored.history().front().captured.id == 2,
           "起点骰点只使用一次，吃子信息可以重建");
    play_one(restored);
    play_one(game);
    expect(same_state(game.get_state(), restored.get_state()) && restored.roll_count() == 8,
           "中途快照重演后继续原骰序");
}

void check_finished() {
    auto state = test_support::make_thinking_state(core::Side::Red, 1);
    state.board.at({3, 4}) = {core::Side::Red, 1};
    state.board.at({0, 4}) = {core::Side::Blue, 1};
    const core::GameSnapshot start{state, {42, 0}};
    const core::MoveRecord win{1, {{3, 4}, {4, 4}}};
    const auto game = core::Game::replay(start, {win});
    expect(game.get_state().winner == core::Side::Red && game.roll_count() == 0,
           "人工指定骰点的起点能重演到终局");
    expect(rejected(start, {win, win}) && rejected(start, {win}, 1), "终局后拒绝走子或掷骰");
}

}  // namespace

int main() {
    check_replay();
    check_snapshot();
    check_finished();
    return test_support::finish();
}
