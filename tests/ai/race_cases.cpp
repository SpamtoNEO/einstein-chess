/// @file tests/ai/race_cases.cpp
/// @brief 核对竞速评分、棋子位置索引和增量更新。

#include <cmath>

#include "ai/ai.h"
#include "ai/piece_positions.h"
#include "ai/race_eval.h"
#include "core/board.h"
#include "core/game.h"
#include "core/rules.h"
#include "game_fixture.h"
#include "search_cases.h"
#include "test_support.h"

using test_support::expect;
using test_support::make_thinking_state;
using test_support::put_piece;

namespace {

void check_positions(const ai::detail::PiecePositions& positions, const core::Board& board) {
    for (const auto side : {core::Side::Red, core::Side::Blue}) {
        for (int id = 1; id <= core::Board::kPiecesPerSide; ++id) {
            expect(positions.find(side, id) == board.find_piece(side, id),
                   "索引中双方每个编号的位置与实际棋盘一致");
        }
    }
}

void check_race_probabilities() {
    // 竞速评估：单子时 T 就是到目标角的距离，先手在等距时获胜。
    core::GameState red_fast = make_thinking_state(core::Side::Red, 1);
    put_piece(red_fast, {3, 4}, core::Side::Red, 1);   // 红 d1
    put_piece(red_fast, {4, 0}, core::Side::Blue, 1);  // 蓝 d4
    expect(std::abs(ai::estimate_win_rate(red_fast) - 1.0) < 1e-6, "竞速：更近的一方胜");

    core::GameState red_slow = make_thinking_state(core::Side::Red, 1);
    put_piece(red_slow, {1, 4}, core::Side::Red, 1);   // 红 d3
    put_piece(red_slow, {2, 0}, core::Side::Blue, 1);  // 蓝 d2
    expect(std::abs(ai::estimate_win_rate(red_slow) - 0.0) < 1e-6, "竞速：更远的一方负");

    core::GameState equal = make_thinking_state(core::Side::Red, 1);
    put_piece(equal, {2, 4}, core::Side::Red, 1);   // 红 d2
    put_piece(equal, {2, 0}, core::Side::Blue, 1);  // 蓝 d2
    expect(std::abs(ai::estimate_win_rate(equal) - 1.0) < 1e-6, "竞速：等距时先手胜");

    core::GameState blue_to_move = make_thinking_state(core::Side::Blue, 1);
    put_piece(blue_to_move, {3, 4}, core::Side::Red, 1);   // 红 d1
    put_piece(blue_to_move, {4, 0}, core::Side::Blue, 1);  // 蓝 d4
    expect(std::abs(ai::estimate_win_rate(blue_to_move) - 0.0) < 1e-6, "竞速：胜率跟随当前行棋方");

    // 蓝方下一手必进角。红方掷到 1~5 都能选 1 号抢先获胜，只有 6 点不行。
    core::GameState split = make_thinking_state(core::Side::Red, 1);
    put_piece(split, {3, 4}, core::Side::Red, 1);
    put_piece(split, {2, 3}, core::Side::Red, 6);
    put_piece(split, {1, 0}, core::Side::Blue, 1);
    expect(std::abs(ai::estimate_win_rate(split) - 5.0 / 6.0) < 1e-12,
           "竞速：按各骰点下的最优选择取平均");

    // 蓝方两子距目标 1 步和 3 步，最迟第 3 手到达。红方也要 3 手，竞速模型下蓝先手必胜。
    core::GameState blue_first = make_thinking_state(core::Side::Blue, 1);
    put_piece(blue_first, {1, 1}, core::Side::Red, 1);
    put_piece(blue_first, {0, 1}, core::Side::Blue, 1);
    put_piece(blue_first, {0, 3}, core::Side::Blue, 6);
    expect(std::abs(ai::estimate_win_rate(blue_first) - 1.0) < 1e-12,
           "竞速：多子先手必胜时累计概率接近 1");

    // 多子局面的分布经过浮点累加，胜率仍应落在 [0,1]。
    core::GameState full = make_thinking_state(core::Side::Red, 1);
    full.board.setup_custom(core::Side::Red, {1, 2, 3, 4, 5, 6});
    full.board.setup_custom(core::Side::Blue, {1, 2, 3, 4, 5, 6});
    const double full_rate = ai::estimate_win_rate(full);
    expect(full_rate >= 0.0 && full_rate <= 1.0, "竞速：满盘胜率在 0 到 1 之间");

    core::GameState sparse = make_thinking_state(core::Side::Blue, 1);
    sparse.board.setup_custom(core::Side::Red, {1, 4, 6, 2, 5, 3});
    sparse.board.setup_custom(core::Side::Blue, {6, 3, 1, 5, 2, 4});
    const double sparse_rate = ai::estimate_win_rate(sparse);
    expect(sparse_rate >= 0.0 && sparse_rate <= 1.0, "竞速：蓝方先手胜率在 0 到 1 之间");
}

void check_incremental_positions() {
    // 同一起点可以平移、吃己方或吃对方。再让蓝方应一步，检查分支之间互不影响。
    auto state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {2, 2}, core::Side::Red, 1);
    put_piece(state, {2, 3}, core::Side::Red, 6);
    put_piece(state, {3, 3}, core::Side::Blue, 1);
    put_piece(state, {3, 4}, core::Side::Blue, 6);
    const ai::detail::RaceCodes codes(state.board);
    const ai::detail::PiecePositions positions(state.board);
    check_positions(positions, state.board);
    for (const auto& move : core::rules::collect_legal_moves(state.rules_view())) {
        const auto next = codes.after(state.board, move);
        const auto moved = positions.after(state.board, move);
        auto child = core::apply_move_and_settle(state, move.from, move.to);
        check_positions(moved, child.board);
        expect(next == ai::detail::RaceCodes(child.board), "红方落子后竞速下标与重算一致");
        child.phase = core::Phase::Thinking;
        child.current_dice = 6;
        for (const auto& reply : core::rules::collect_legal_moves(child.rules_view())) {
            const auto result = next.after(child.board, reply);
            const auto end = core::apply_move_and_settle(child, reply.from, reply.to);
            check_positions(moved.after(child.board, reply), end.board);
            expect(result == ai::detail::RaceCodes(end.board), "蓝方应手后竞速下标与重算一致");
        }
    }
}

}  // namespace

void search_cases::check_race_evaluation() {
    check_race_probabilities();
    check_incremental_positions();
}
