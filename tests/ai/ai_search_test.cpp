/// @file tests/ai/ai_search_test.cpp
/// @brief AI 搜索回归：竞速评估、战术选择与固定种子复现。
///
/// 覆盖立即获胜、吃光对方、阻止对方下一步获胜、竞速胜率与先手、吃己方棋子
/// 改善竞速、同分时推进/斜向优先、降级选子、Botzone 式 current_side 与
/// player1_side 不一致、固定种子复现，以及整局双方都由 AI 走子不产非法着法。

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "ai/ai.h"
#include "ai/ai_internal.h"
#include "ai/expectiminimax.h"
#include "ai/fnv1a.h"
#include "ai/graph.h"
#include "ai/mcts.h"
#include "ai/ntuple.h"
#include "ai/piece_positions.h"
#include "ai/race_eval.h"
#include "ai/transposition.h"
#include "core/board.h"
#include "core/dice.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "core/validation.h"
#include "game_fixture.h"
#include "test_directory.h"
#include "test_support.h"

using test_support::expect;
using test_support::make_thinking_state;
using test_support::put_piece;

namespace {

/// @brief n-tuple 测试权重。
constexpr const char* kNtuplePath = "test_ai_search_ntuple.bin";
constexpr const char* kMissingNtuplePath = "test_ai_search_missing.bin";

std::vector<std::uint8_t> read_bytes(const char* path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void write_bytes(const char* path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
}

bool load_throws(const char* path) {
    try {
        [[maybe_unused]] const ai::detail::NtupleWeights& ignored =
            ai::detail::NtupleWeights::load(path);
        return false;
    } catch (const std::runtime_error&) {
        return true;
    }
}

ai::detail::TranspositionTable::Key table_key(const core::GameState& state, int depth) {
    return {ai::detail::PiecePositions(state.board), state.current_side, depth};
}

void check_positions(const ai::detail::PiecePositions& positions, const core::Board& board) {
    for (const auto side : {core::Side::Red, core::Side::Blue}) {
        for (int id = 1; id <= core::Board::kPiecesPerSide; ++id) {
            expect(positions.find(side, id) == board.find_piece(side, id),
                   "索引中双方每个编号的位置与实际棋盘一致");
        }
    }
}

core::GameState budget_test_state() {
    core::GameState state = make_thinking_state(core::Side::Red, 2);
    put_piece(state, {3, 3}, core::Side::Red, 1);
    put_piece(state, {2, 2}, core::Side::Red, 2);
    put_piece(state, {0, 4}, core::Side::Blue, 1);
    put_piece(state, {1, 4}, core::Side::Blue, 2);
    return state;
}

// 搜索本身的回归用例保留无表配置，避免小残局直接查表，绕过待测算法。
ai::PlayerConfig without_table(ai::Level level) {
    auto config = *ai::level_preset(level);
    config.use_endgame_table = false;
    return config;
}

core::Move choose(const core::GameState& state, int depth) {
    auto config = without_table(ai::Level::Search);
    config.expectiminimax.max_depth = depth;
    return ai::decide_move(state, config);
}

}  // namespace

int main() {
    // 1. 立即获胜：红方 (3,3) 一步进 (4,4)。
    {
        core::GameState state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {3, 3}, core::Side::Red, 1);
        put_piece(state, {0, 4}, core::Side::Blue, 1);
        put_piece(state, {1, 4}, core::Side::Blue, 2);
        const core::Move move = choose(state, 2);
        const core::Move expected{{3, 3}, {4, 4}};
        expect(move == expected, "立即获胜的着法被选中");
        expect(core::rules::check_move(state.rules_view(), move.from, move.to).empty(),
               "获胜着法合法");
    }

    // 2. 吃光对方：红方吃掉蓝方最后一枚棋子。
    {
        core::GameState state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {2, 2}, core::Side::Red, 1);
        put_piece(state, {3, 3}, core::Side::Blue, 1);
        const core::Move move = choose(state, 2);
        const core::Move expected{{2, 2}, {3, 3}};
        expect(move == expected, "吃光对方最后一枚棋子");
    }

    // 3. 阻止对方下一步获胜：蓝方 (1,1) 下一手可进 (0,0)，红方必须吃掉它。
    {
        core::GameState state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {0, 0}, core::Side::Red, 1);
        put_piece(state, {1, 1}, core::Side::Blue, 1);
        const core::Move move = choose(state, 2);
        const core::Move expected{{0, 0}, {1, 1}};
        expect(move == expected, "挡住对方下一步获胜");
    }

    // 4. 竞速评估：单子时 T 就是到目标角的距离，先手在等距时获胜。
    {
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
        expect(std::abs(ai::estimate_win_rate(blue_to_move) - 0.0) < 1e-6,
               "竞速：胜率跟随当前行棋方");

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

    // 同一起点可以平移、吃己方或吃对方。再让蓝方应一步，检查分支之间互不影响。
    {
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

    // 5. 送子：吃掉己方更靠前的 2 号，让 1 号直接进入 d1；竞速模型不扣"材料分"。
    {
        core::GameState state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {2, 2}, core::Side::Red, 1);   // 红 1 号 d2
        put_piece(state, {3, 3}, core::Side::Red, 2);   // 红 2 号 d1
        put_piece(state, {2, 0}, core::Side::Blue, 1);  // 蓝 d2
        put_piece(state, {0, 2}, core::Side::Blue, 2);  // 蓝 d2
        const core::Move move = choose(state, 2);
        const core::Move expected{{2, 2}, {3, 3}};
        expect(move == expected, "可以吃己方棋子来改善竞速");
    }

    // 两段相邻分差都在容差内，最低分与最高分的差距却已超出容差。
    {
        constexpr double gap = ai::detail::kMoveTieEpsilon;
        const double outside = std::nextafter(gap, 1.0);
        expect(ai::detail::tied_score(0.0, gap) && ai::detail::tied_score(-gap, 0.0),
               "分差恰好等于容差时并列");
        expect(!ai::detail::tied_score(0.0, outside), "刚超过容差时不再并列");

        auto state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {2, 1}, core::Side::Red, 1);
        put_piece(state, {4, 3}, core::Side::Blue, 1);
        const ai::detail::ScoredMove low{{{2, 1}, {3, 2}}, 0.0};
        const ai::detail::ScoredMove middle{{{2, 1}, {2, 2}}, 0.75 * gap};
        const ai::detail::ScoredMove high{{{2, 1}, {3, 1}}, 1.5 * gap};
        expect(ai::detail::pick_best_move(state, {low, middle, high}) == middle.move &&
                   ai::detail::pick_best_move(state, {middle, high, low}) == middle.move,
               "最高分和中间分并列，低分斜走不能入选，调整枚举顺序不改变优先级");
    }

    // 5b. 同分时优先推进：蓝 (3,3) d3、红 (4,0) d4，dice1；depth4 三个根着法
    //     都同分，但 (2,3)/(3,2) 不推进。先按走完距离过滤，再优先斜向。
    {
        core::GameState state = make_thinking_state(core::Side::Blue, 1);
        put_piece(state, {3, 3}, core::Side::Blue, 1);
        put_piece(state, {4, 0}, core::Side::Red, 1);
        ai::set_random_seed(123);
        const core::Move move = choose(state, 4);
        expect(move.to.x == 2 && move.to.y == 2, "同分时先推进再斜向");
    }

    // 6. 降级选子：掷 3 且只有 1、6 号，只能从这两个编号出发。
    {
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

    // 7. Botzone 会把 player1_side 固定为红方；AI 必须按 current_side 行棋。
    {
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

    // 8. 固定种子 + 固定深度可复现。
    {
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

    // 8b. MCTS 固定配置可复现，并且不会放过对方的进角威胁。
    {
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

    // 双方各剩一子，所有骰面都能走。斜走能赢竞速，却会输掉这盘棋。
    {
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

    // 蓝方走到 (2,0) 或 (2,1) 都会被红方直接吃掉。双方只剩一子，六个骰面等效。
    {
        auto state = make_thinking_state(core::Side::Blue, 4);
        put_piece(state, {3, 1}, core::Side::Blue, 6);
        put_piece(state, {1, 0}, core::Side::Red, 1);
        const auto before = state;
        ai::set_random_seed(2026);
        const core::Move move = ai::decide_move(state, without_table(ai::Level::Mcts));
        expect(move == core::Move{{3, 1}, {3, 0}}, "MCTS 蓝方沿横向避开下一手被吃");
        expect(test_support::same_state(state, before), "MCTS 模拟结束后保留原局面和骰点");
    }

    // 双方各剩一子，骰点不影响可选走法。红方只有向右能保证取胜。
    {
        auto state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {2, 0}, core::Side::Red, 1);
        put_piece(state, {3, 3}, core::Side::Blue, 1);
        auto config = without_table(ai::Level::Mcts);
        config.mcts.playouts = 30;
        ai::set_random_seed(42);
        const core::Move move = ai::decide_move(state, config);
        expect(move == core::Move{{2, 0}, {2, 1}}, "MCTS 模拟中双方优先走立即获胜的棋");
    }

    // 9. 只有一个合法着法时直接返回（红方在 (4,3) 只能进 (4,4)）。
    {
        core::GameState state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {4, 3}, core::Side::Red, 1);
        put_piece(state, {0, 4}, core::Side::Blue, 1);
        const core::Move move = choose(state, 1);
        const core::Move expected{{4, 3}, {4, 4}};
        expect(move == expected, "唯一合法着法直接返回");
    }

    // 10. 非思考阶段拒绝；思考阶段但没有骰子则报告无路可走。
    {
        core::GameState idle;
        bool phase_threw = false;
        try {
            [[maybe_unused]] const core::Move ignored = ai::decide_move(idle);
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
            [[maybe_unused]] const core::Move ignored = ai::decide_move(no_dice);
        } catch (const std::invalid_argument&) {
            no_move_threw = true;
        }
        expect(no_move_threw, "缺骰子时报无路可走");
    }

    // 11. 整局对弈：双方都由搜索 AI 走子，所有决策必须通过 core 规则校验。
    {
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
        expect(final_state.phase == core::Phase::GameOver,
               "两边都用期望搜索档时会在 200 手内分出胜负");
        if (final_state.phase == core::Phase::GameOver) {
            expect(final_state.winner == core::rules::check_winner(final_state.board),
                   "终局记录的胜者与规则判定一致");
        }
        expect(made_moves >= 5, "整局至少走了若干步");
    }

    // 12. n-tuple：权重文件往返、推理确定性，以及 n-tuple 评估配置的固定种子复现。
    {
        const test_support::TestDirectory sandbox;
        ai::detail::NtupleWeights weights;
        weights.save(kNtuplePath);

        core::GameState ntuple_state = make_thinking_state(core::Side::Red, 1);
        put_piece(ntuple_state, {0, 0}, core::Side::Red, 1);
        put_piece(ntuple_state, {2, 2}, core::Side::Red, 2);
        put_piece(ntuple_state, {4, 4}, core::Side::Blue, 1);

        const ai::detail::NtupleWeights loaded = ai::detail::NtupleWeights::load(kNtuplePath);
        expect(loaded.tuples().size() == ai::detail::kNtupleTupleCount, "n-tuple 布局数量往返一致");
        expect(loaded.weights().size() == ai::detail::kNtupleWeightCount,
               "n-tuple 权重数量往返一致");
        expect(std::abs(loaded.value(ntuple_state, core::Side::Red) - 0.5) < 1e-9,
               "零权重 n-tuple 的估值是 0.5");

        // 改一个确实命中当前局面的权重，估值必须偏离 0.5。
        ai::detail::NtupleWeights nonzero = loaded;
        const std::size_t active = loaded.active_indices(ntuple_state).front();
        nonzero.weights()[active] = 1.0f;
        expect(std::abs(nonzero.value(ntuple_state, core::Side::Red) - 0.5) > 1e-6,
               "非零权重会改变 n-tuple 估值");

        // 先用不同的权重尝试覆盖，检查原文件的每个字节都保持不变。
        const auto valid_bytes = read_bytes(kNtuplePath);
        bool overwrite_rejected = false;
        try {
            nonzero.save(kNtuplePath);
        } catch (const std::runtime_error&) {
            overwrite_rejected = true;
        }
        expect(overwrite_rejected && read_bytes(kNtuplePath) == valid_bytes, "已有权重不可被覆盖");

        // 非有限权重既不能保存，也不能从文件加载；否则一次 NaN 学习率会把整份模型
        // 写坏，且加载端看起来一切正常。
        ai::detail::NtupleWeights nonfinite;
        nonfinite.weights()[0] = std::nanf("");
        bool save_rejected = false;
        try {
            nonfinite.save(kMissingNtuplePath);
        } catch (const std::runtime_error&) {
            save_rejected = true;
        }
        expect(save_rejected, "n-tuple 保存拒绝非有限权重");

        // 再构造一个 checksum 正确、但权重含 NaN 的文件，确认加载端也会拒绝。
        auto nan_bytes = valid_bytes;
        expect(!nan_bytes.empty(), "n-tuple 权重文件可读");
        const std::size_t payload_size = nan_bytes.size() - sizeof(std::uint64_t);
        const std::size_t weight_offset =
            payload_size - ai::detail::kNtupleWeightCount * sizeof(float);
        const float nan_weight = std::nanf("");
        std::memcpy(nan_bytes.data() + weight_offset, &nan_weight, sizeof(float));
        const std::uint64_t checksum = ai::detail::fnv1a64(nan_bytes.data(), payload_size);
        for (std::size_t i = 0; i < sizeof(std::uint64_t); ++i) {
            nan_bytes[payload_size + i] = static_cast<std::uint8_t>(checksum >> (8 * i));
        }
        write_bytes(kNtuplePath, nan_bytes);
        expect(load_throws(kNtuplePath), "n-tuple 加载拒绝校验和正确但含 NaN 的权重");
        write_bytes(kNtuplePath, valid_bytes);

        auto config = without_table(ai::Level::Mcts);
        config.eval = ai::EvalKind::Ntuple;
        config.weights_path = kNtuplePath;
        config.mcts.playouts = 200;
        config.mcts.leaf_search_depth = 1;
        ai::set_random_seed(2026);
        const core::Move first = ai::decide_move(ntuple_state, config);
        ai::set_random_seed(2026);
        const core::Move second = ai::decide_move(ntuple_state, config);
        expect(first == second, "n-tuple 档固定种子与配置复现同一着法");
        expect(core::rules::check_move(ntuple_state.rules_view(), first.from, first.to).empty(),
               "n-tuple 档着法合法");

        auto search_ntuple = without_table(ai::Level::Search);
        search_ntuple.eval = ai::EvalKind::Ntuple;
        search_ntuple.weights_path = kNtuplePath;
        search_ntuple.expectiminimax.max_depth = 2;
        ai::set_random_seed(2026);
        const core::Move search_first = ai::decide_move(ntuple_state, search_ntuple);
        ai::set_random_seed(2026);
        const core::Move search_second = ai::decide_move(ntuple_state, search_ntuple);
        expect(search_first == search_second, "期望搜索 + n-tuple 固定种子复现同一着法");
        expect(
            core::rules::check_move(ntuple_state.rules_view(), search_first.from, search_first.to)
                .empty(),
            "期望搜索 + n-tuple 着法合法");

        // 损坏/缺失的权重文件必须抛出可诊断异常，而不是返回半初始化权重。
        std::vector<std::uint8_t> corrupt = valid_bytes;
        corrupt.back() ^= 0xFFU;
        write_bytes(kNtuplePath, corrupt);
        expect(load_throws(kNtuplePath), "n-tuple checksum 损坏被拒绝");

        corrupt = valid_bytes;
        corrupt.front() ^= 0xFFU;
        write_bytes(kNtuplePath, corrupt);
        expect(load_throws(kNtuplePath), "n-tuple magic 损坏被拒绝");

        corrupt = valid_bytes;
        corrupt.pop_back();
        write_bytes(kNtuplePath, corrupt);
        expect(load_throws(kNtuplePath), "n-tuple 文件截断被拒绝");

        expect(load_throws(kMissingNtuplePath), "n-tuple 权重缺失被拒绝");
    }

    // 13. 有界图搜索：小预算下仍应找到立即获胜，并在固定种子下复现。
    {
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

    // 红 1 斜走会吃掉红 3，蓝方下手就能吃光红方。竞速表却把这步也估为必胜。
    {
        core::GameState state = make_thinking_state(core::Side::Red, 2);
        put_piece(state, {1, 1}, core::Side::Red, 1);
        put_piece(state, {2, 2}, core::Side::Red, 3);
        put_piece(state, {3, 2}, core::Side::Blue, 1);

        auto config = without_table(ai::Level::Graph);
        config.graph.max_nodes = 1;
        const core::Move win{{2, 2}, {3, 2}};
        expect(ai::decide_move(state, config) == win, "图搜索优先吃光对手，即使边界估值同分");
    }

    // 三步的竞速分都为必胜，但斜走会被蓝 1 吃光。掷出 1 走蓝 1，掷出 2～6 都走蓝 2。
    {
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

    // 向下只怕蓝 1，向右和斜走只怕蓝 2。两组若各算一半，三步同分就会误选斜走。
    {
        core::GameState state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {2, 2}, core::Side::Red, 1);
        put_piece(state, {4, 2}, core::Side::Blue, 1);
        put_piece(state, {3, 4}, core::Side::Blue, 2);

        auto config = without_table(ai::Level::Graph);
        config.graph.max_nodes = 1 + 3 * 2;
        expect(ai::decide_move(state, config) == core::Move{{2, 2}, {3, 2}},
               "图搜索按骰面概率加权，避开五个骰面都能走的蓝 2");
    }

    // 蓝 6 先吃红 1，剩下的红 6 无论骰点都只能走到 (4,2)，蓝方再吃即胜。
    {
        core::GameState state = make_thinking_state(core::Side::Blue, 4);
        put_piece(state, {4, 4}, core::Side::Blue, 6);
        put_piece(state, {4, 3}, core::Side::Red, 1);
        put_piece(state, {4, 1}, core::Side::Red, 6);

        const core::Move move = ai::decide_move(state, without_table(ai::Level::Graph));
        expect(move == core::Move{{4, 4}, {4, 3}}, "图搜索识别蓝方连续吃子的必胜路线");
    }

    // 14. 置换表只缓存机会节点：键含深度与行棋方，不含骰点。
    {
        core::GameState state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {3, 3}, core::Side::Red, 1);
        put_piece(state, {0, 4}, core::Side::Blue, 1);

        ai::detail::TranspositionTable table(2);
        table.store(table_key(state, 3), {0.25, false});
        ai::detail::SearchValue value;
        expect(table.lookup(table_key(state, 3), value) && value.score == 0.25 && !value.solved,
               "置换表保留评分仍依赖静态评估的信息");
        expect(!table.lookup(table_key(state, 2), value), "置换表不命中不同深度");
        expect(!table.lookup(table_key(state, 0), value), "置换表不缓存叶子层");

        core::GameState other_side = state;
        other_side.current_side = core::Side::Blue;
        expect(!table.lookup(table_key(other_side, 3), value), "置换表不命中不同行棋方");

        // 骰点不参与机会节点键：同一棋盘/行棋方/深度应复用。
        core::GameState other_dice = state;
        other_dice.current_dice = 4;
        expect(table.lookup(table_key(other_dice, 3), value), "置换表忽略骰点");

        // 一个桶强制所有键冲突。两项同深时仍须核对完整棋盘。
        ai::detail::TranspositionTable tiny(1);
        const auto a = table_key(state, 3);
        auto another = state;
        put_piece(another, {0, 0}, core::Side::Red, 6);
        const auto b = table_key(another, 3);
        const auto shallow = table_key(another, 1);
        const auto deep = table_key(state, 5);
        tiny.begin_turn(core::Side::Red, true);
        tiny.store(a, {0.5, false});
        expect(!tiny.lookup(b, value), "同桶同深的不同棋盘不混用");
        tiny.store(b, {0.75, false});
        tiny.store(b, {0.25, true});
        expect(tiny.lookup(b, value) && value.score == 0.25 && value.solved && tiny.size() == 2,
               "覆盖已有键时同时更新评分和算到底标记");
        tiny.store(shallow, {0.1, false});
        expect(tiny.full_skips() == 1 && !tiny.lookup(shallow, value), "本回合保留更深的两项");
        tiny.store(deep, {0.6, false});
        tiny.begin_turn(core::Side::Red, true);
        tiny.begin_turn(core::Side::Red, true);
        expect(tiny.lookup(b, value) && value.solved, "隔两个己方回合仍可命中，命中后刷新回合");
        tiny.store(shallow, {0.1, false});
        expect(!tiny.lookup(deep, value) && tiny.lookup(b, value) && tiny.lookup(shallow, value),
               "即使结果更深，也优先替换较久没用的记录");
        tiny.begin_turn(core::Side::Blue, true);
        expect(!tiny.lookup(b, value), "换根方时旧评分失效");
        tiny.store(b, {0.25, true});
        tiny.begin_turn(core::Side::Blue, false);
        expect(!tiny.lookup(b, value), "关闭四子表后不能复用开表时的结果");
        tiny.store(b, {0.25, true});
        tiny.clear();
        expect(tiny.size() == 0 && !tiny.lookup(b, value), "新局不命中旧记录");
        tiny.store(a, {0.5, false});
        tiny.store(b, {0.75, false});
        tiny.store(deep, {0.6, false});
        expect(!tiny.lookup(a, value) && tiny.lookup(b, value), "清表后同深替换顺序与新表一致");
    }

    // 14b. 深度键必须完整：255/256/270 不能互相覆盖或命中。
    {
        core::GameState state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {3, 3}, core::Side::Red, 1);
        put_piece(state, {0, 4}, core::Side::Blue, 1);

        ai::detail::TranspositionTable table;
        ai::detail::SearchValue value;
        table.store(table_key(state, 255), {0.255, false});
        table.store(table_key(state, 256), {0.256, false});
        table.store(table_key(state, 270), {0.270, true});
        expect(table.lookup(table_key(state, 255), value) && value.score == 0.255,
               "置换表深度 255 独立");
        expect(table.lookup(table_key(state, 256), value) && value.score == 0.256,
               "置换表深度 256 独立");
        expect(table.lookup(table_key(state, 270), value) && value.score == 0.270,
               "置换表深度 270 独立");
    }

    // 掷出 2 或 3 都能选红 1 和红 4。按棋子去重后，这两个骰面仍要各算一次。
    {
        auto state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {3, 3}, core::Side::Red, 1);
        put_piece(state, {0, 2}, core::Side::Red, 4);
        put_piece(state, {1, 1}, core::Side::Blue, 1);
        const double win = ai::detail::search_move_node(state, 1, core::Side::Red);
        state.current_dice = 4;
        expect(ai::detail::search_move_node(state, 1, core::Side::Red) == 0.0,
               "红 4 走完后蓝方必能进角，竞速评分为零");
        state.phase = core::Phase::ThrowingDice;
        state.current_dice.reset();
        // 掷出 4、5、6 仍然只能走零分的红 4。
        const double score = ai::detail::search_chance_node(state, 1, core::Side::Red);
        expect(std::abs(score - win / 2) < 1e-12, "零分棋子仍在场，不能把它的骰面都让给红 1");
        for (const auto root : {core::Side::Red, core::Side::Blue}) {
            double sum = 0.0;
            auto rolled = state;
            rolled.phase = core::Phase::Thinking;
            for (int dice = 1; dice <= core::kDiceFaceCount; ++dice) {
                rolled.current_dice = dice;
                sum += ai::detail::search_move_node(rolled, 2, root);
            }
            const double value = ai::detail::search_chance_node(state, 2, root);
            expect(std::abs(value - sum / core::kDiceFaceCount) < 1e-12,
                   "按棋子去重与逐骰搜索的平均分一致");
        }
    }

    // 红方走完后，蓝 1 和蓝 4 各能走到三个空格。竞速表只会看到三组距离，
    // 分别是都不变、蓝 1 走近、蓝 4 走近。每步红棋还要计入一次蓝方掷骰节点。
    {
        auto state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {0, 0}, core::Side::Red, 1);
        put_piece(state, {3, 2}, core::Side::Blue, 1);
        put_piece(state, {4, 1}, core::Side::Blue, 4);
        ai::ExpectiminimaxConfig options;
        options.max_depth = 2;
        const auto race = ai::detail::choose_expectiminimax(state, options);
        expect(race.stats.nodes == 3 * (1 + 3) && !race.stats.solved,
               "每个掷骰局面只评估三组不同的距离，复用估分仍未算到底");
        const ai::detail::NtupleWeights weights;
        const auto ntuple = ai::detail::choose_expectiminimax(state, options, &weights);
        expect(ntuple.stats.nodes == 3 * (1 + 6), "n-tuple 按具体落点分别评估");
    }

    // 向下和右下都能走近一格，但只有右下能吃掉蓝方最后一子。
    {
        auto state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {1, 2}, core::Side::Red, 1);
        put_piece(state, {2, 3}, core::Side::Blue, 1);
        state.phase = core::Phase::ThrowingDice;
        state.current_dice.reset();
        expect(ai::detail::search_chance_node(state, 1, core::Side::Red) > 1.0,
               "吃光对手按终局计分，不能复用走到空格的评分");

        state.board.at({2, 3}) = {};
        put_piece(state, {3, 2}, core::Side::Blue, 1);
        expect(ai::detail::search_chance_node(state, 2, core::Side::Red) == 1.0,
               "多搜一层时向下会被吃，右下能抢先到达，必须分别搜索");
    }

    // 14c. 真实搜索命中：第二次调用必须命中，且与无表结果一致。
    {
        core::GameState state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {3, 3}, core::Side::Red, 1);
        put_piece(state, {0, 4}, core::Side::Blue, 1);

        ai::detail::TranspositionTable table(4096);
        const double plain_value = ai::detail::search_chance_node(state, 3, core::Side::Red);
        const double first_value =
            ai::detail::search_chance_node(state, 3, core::Side::Red, nullptr, &table);
        const std::size_t first_hits = table.hits();
        const std::size_t first_size = table.size();
        const double second_value =
            ai::detail::search_chance_node(state, 3, core::Side::Red, nullptr, &table);

        expect(std::fabs(first_value - plain_value) < 1e-12, "置换表不改变机会节点根值");
        expect(std::fabs(second_value - plain_value) < 1e-12, "置换表第二次搜索根值一致");
        expect(table.hits() > first_hits, "置换表第二次搜索发生命中");
        expect(table.size() == first_size, "置换表第二次搜索不重复插入");
        ai::detail::SearchValue cached;
        expect(table.lookup(table_key(state, 3), cached) && cached.solved,
               "红方即使先直走，第二次也必然进角，三层已能算到底");

        // 预先缓存两个非终局分支。第二层只能看到蓝方回应，轮到红方时仍要估分。
        for (core::Pos to : {core::Pos{3, 4}, core::Pos{4, 3}}) {
            const auto child = core::apply_move_and_settle(state, {3, 3}, to);
            [[maybe_unused]] const double ignored =
                ai::detail::search_chance_node(child, 1, core::Side::Red, nullptr, &table);
        }
        const auto hits = table.hits();
        [[maybe_unused]] const double ignored =
            ai::detail::search_chance_node(state, 2, core::Side::Red, nullptr, &table);
        expect(
            table.hits() == hits + 2 && table.lookup(table_key(state, 2), cached) && !cached.solved,
            "所有非终局分支都命中缓存时仍须传回未算到底的标记");
    }

    // 15. 迭代加深：预算充足时到达最大深度，并与固定深度结果一致。
    {
        const auto state = budget_test_state();

        ai::ExpectiminimaxConfig options;
        options.min_depth = 1;
        options.max_depth = 4;
        // 两项预算都为零时只搜固定深度，无法覆盖逐层加深。
        options.node_budget = ai::kMaxNodeBudget;
        const ai::detail::SearchOutcome outcome = ai::detail::choose_expectiminimax(state, options);
        expect(outcome.stats.depth_reached == 4, "预算充足时到达最大深度");
        expect(!outcome.stats.solved, "达到深度上限时仍有分支需要估分");
        expect(outcome.stats.nodes > 0, "迭代加深统计到节点数");
        // 机会节点单独计数：数量应介于 0 与总节点数之间，且深度 4 必然出现。
        expect(outcome.stats.chance_nodes > 0, "统计到机会节点数");
        expect(outcome.stats.chance_nodes <= outcome.stats.nodes, "机会节点数不超过总节点数");
        expect(outcome.stats.tt_full_skips == 0, "小残局逐层加深时没有因桶冲突而放弃写入");
        expect(outcome.move == ai::detail::choose_expectiminimax(state, 4, nullptr),
               "预算充足时与固定深度结果一致");
    }

    // 红方斜走立即获胜，另外两步都让蓝方下一手进角。第二层才知道所有分支的结局。
    {
        auto state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {3, 3}, core::Side::Red, 1);
        put_piece(state, {0, 1}, core::Side::Blue, 1);
        ai::ExpectiminimaxConfig options;
        options.node_budget = 100;
        const auto result = ai::detail::choose_expectiminimax(state, options);
        expect(result.stats.solved && result.stats.depth_reached == 2, "全树到达终局后停止加深");
        expect(result.move == core::Move{{3, 3}, {4, 4}}, "提前停止采用本轮完整结果");

        options.max_depth = 0;
        options.node_budget = result.stats.nodes;
        const auto partial = ai::detail::choose_expectiminimax(state, options);
        expect(!partial.stats.solved && partial.stats.depth_reached == 1,
               "最后一个分支被预算打断时不能标成已算到底");

        const auto child = core::apply_move_and_settle(state, {3, 3}, {3, 4});
        ai::detail::TranspositionTable table;
        const double score =
            ai::detail::search_chance_node(child, 1, core::Side::Red, nullptr, &table);
        ai::detail::SearchValue cached;
        expect(table.lookup(table_key(child, 1), cached) && cached.solved && cached.score == score,
               "置换表保留全部到达终局的搜索结果");
    }

    // 红 1 的三个目标格都有棋子。无论吃哪一枚，剩下的四子都能直接查表。
    {
        auto state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {2, 2}, core::Side::Red, 1);
        put_piece(state, {3, 2}, core::Side::Red, 2);
        put_piece(state, {2, 3}, core::Side::Red, 3);
        put_piece(state, {3, 3}, core::Side::Blue, 1);
        put_piece(state, {4, 4}, core::Side::Blue, 2);
        ai::ExpectiminimaxConfig options;
        options.node_budget = 100;
        options.max_depth = 0;
        const auto result = ai::detail::choose_expectiminimax(
            state, options, nullptr, ai::detail::endgame::Probe(state.board));
        expect(result.stats.solved && result.stats.depth_reached == 1,
               "所有走法都查到表时第一层即可停止");
        const auto without = ai::detail::choose_expectiminimax(state, options);
        expect(!without.stats.solved && without.stats.depth_reached > 1,
               "关表时同一局面仍需继续搜索");
    }

    // 两枚棋子各自沿棋盘边缘绕行，可以走满 14 手仍不分胜负。第 15 手红方必到终点。
    {
        auto state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {0, 0}, core::Side::Red, 1);
        put_piece(state, {4, 4}, core::Side::Blue, 1);
        auto options = ai::kBotzoneConfig.expectiminimax;
        options.time_budget_ms = 0;
        options.node_budget = ai::kMaxNodeBudget;
        const auto result = ai::detail::choose_expectiminimax(state, options);
        expect(result.stats.solved && result.stats.depth_reached == 15,
               "不限深度时跨过八层，直到最长分支也结束");
    }

    // 16. 节点预算耗尽：停在较浅的完整层，仍返回合法着法。
    {
        const auto state = budget_test_state();

        ai::ExpectiminimaxConfig options;
        options.min_depth = 1;
        options.max_depth = 6;
        options.node_budget = 50;
        const ai::detail::SearchOutcome outcome = ai::detail::choose_expectiminimax(state, options);
        expect(outcome.stats.nodes <= 50, "节点数不超过预算");
        expect(outcome.stats.depth_reached < 6, "预算耗尽时达不到最大深度");
        expect(outcome.stats.depth_reached >= 1, "该局面的预算足以完成第一层");
        expect(outcome.move ==
                   ai::detail::choose_expectiminimax(state, outcome.stats.depth_reached, nullptr),
               "未完成的搜索层不覆盖上一个完整深度的走法");
        expect(
            core::rules::check_move(state.rules_view(), outcome.move.from, outcome.move.to).empty(),
            "预算耗尽时返回合法着法");
    }

    // 红方斜走在枚举中排最后，但第一层选中了它。蓝方在边线上，只有一步回应。
    {
        auto state = make_thinking_state(core::Side::Red, 1);
        put_piece(state, {0, 0}, core::Side::Red, 1);
        put_piece(state, {4, 0}, core::Side::Blue, 1);
        ai::detail::TranspositionTable table(1);
        ai::ExpectiminimaxConfig options;
        // 第一层估分三次，第二层只够算完一个分支（掷骰和回应各一次），第六个节点中断。
        options.node_budget = 6;
        const auto result = ai::detail::choose_expectiminimax(state, options, nullptr, {}, &table);
        const core::Move diagonal{{0, 0}, {1, 1}};
        expect(result.stats.depth_reached == 1 && result.move == diagonal,
               "第二层中断后沿用第一层选中的斜走");
        const auto child = core::apply_move_and_settle(state, diagonal.from, diagonal.to);
        ai::detail::SearchValue cached;
        expect(table.size() == 1 && table.lookup(table_key(child, 1), cached),
               "加深时先算完上一层选中的走法并缓存结果");
    }

    // 只进入第一步的掷骰节点和它的第一个分支，预算就耗尽。该节点尚无完整评分。
    {
        const auto state = budget_test_state();
        ai::detail::TranspositionTable table(4096);
        ai::ExpectiminimaxConfig options;
        options.min_depth = 3;
        options.max_depth = 3;
        options.node_budget = 2;
        const auto partial = ai::detail::choose_expectiminimax(state, options, nullptr, {}, &table);
        expect(partial.stats.depth_reached == 0 && table.size() == 0, "被打断的分支不能写入缓存");

        options.node_budget = 0;
        const auto first = ai::detail::choose_expectiminimax(state, options, nullptr, {}, &table);
        const auto again = ai::detail::choose_expectiminimax(state, options, nullptr, {}, &table);
        expect(again.move == first.move && again.stats.nodes < first.stats.nodes,
               "完整子树可以跨手复用");
        const ai::detail::NtupleWeights weights;
        const auto changed =
            ai::detail::choose_expectiminimax(state, options, &weights, {}, &table);
        const auto independent = ai::detail::choose_expectiminimax(state, options, &weights);
        expect(changed.move == independent.move && changed.stats.nodes == independent.stats.nodes,
               "切换评估函数后不复用竞速表的结果");
        const auto back = ai::detail::choose_expectiminimax(state, options, nullptr, {}, &table);
        expect(back.move == first.move && back.stats.nodes == first.stats.nodes,
               "切回竞速表后也不复用权重评估的结果");
    }

    // 17. 节点预算口径确定：同样输入两次调用得到同样的节点数与着法。
    {
        const auto state = budget_test_state();

        ai::ExpectiminimaxConfig options;
        options.min_depth = 1;
        options.max_depth = 8;
        options.node_budget = 5000;
        const ai::detail::SearchOutcome first = ai::detail::choose_expectiminimax(state, options);
        const ai::detail::SearchOutcome second = ai::detail::choose_expectiminimax(state, options);
        expect(first.stats.nodes == second.stats.nodes, "节点预算耗尽的节点数确定");
        expect(first.stats.depth_reached == second.stats.depth_reached, "节点预算耗尽的深度确定");
        expect(first.move == second.move, "节点预算耗尽的着法确定");
    }

    // 18. 搜索配置校验：深度阶梯与预算的取值范围。
    {
        ai::PlayerConfig config;
        expect(ai::is_valid_player_config(config), "默认搜索配置合法");

        config.expectiminimax.min_depth = 0;
        expect(!ai::is_valid_player_config(config), "拒绝 min_depth 小于 1");
        config.expectiminimax.min_depth = 3;
        config.expectiminimax.max_depth = 2;
        expect(!ai::is_valid_player_config(config), "拒绝 min_depth 大于 max_depth");
        config.expectiminimax.min_depth = 1;
        config.expectiminimax.max_depth = 0;
        expect(!ai::is_valid_player_config(config), "没有预算时必须给出固定深度");
        config.expectiminimax.node_budget = 100;
        expect(ai::is_valid_player_config(config), "有节点预算时可以不设深度上限");
        config.expectiminimax.min_depth = ai::kMaxSearchDepth + 1;
        expect(!ai::is_valid_player_config(config), "不限深度也要校验起始深度");
        config.expectiminimax.min_depth = 1;
        config.expectiminimax.max_depth = -1;
        expect(!ai::is_valid_player_config(config), "拒绝负数搜索深度");
        config.expectiminimax.max_depth = 5;
        config.expectiminimax.node_budget = -1;
        expect(!ai::is_valid_player_config(config), "拒绝负数节点预算");
        config.expectiminimax.node_budget = 0;
        config.expectiminimax.time_budget_ms = -1;
        expect(!ai::is_valid_player_config(config), "拒绝负数墙钟预算");
    }

    // 19. 墙钟预算耗尽：标记被截断、仍返回合法着法，且节点预算为 0 时也会开启迭代加深。
    {
        auto state = make_thinking_state(core::Side::Red, 1);
        state.board.setup_custom(core::Side::Red, ai::decide_layout());
        state.board.setup_custom(core::Side::Blue, ai::decide_layout());

        ai::ExpectiminimaxConfig options;
        options.min_depth = 1;
        options.max_depth = 0;
        options.time_budget_ms = 1;
        const ai::detail::SearchOutcome outcome = ai::detail::choose_expectiminimax(state, options);
        expect(outcome.stats.time_aborted, "墙钟耗尽时标记被截断");
        expect(!outcome.stats.solved, "超时回退不能标记为算到底");
        expect(
            core::rules::check_move(state.rules_view(), outcome.move.from, outcome.move.to).empty(),
            "墙钟耗尽时返回合法着法");
    }

    {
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
                   [[maybe_unused]] const auto ignored = ai::detail::search_move_node(
                       state, 4, state.current_side, nullptr, nullptr, {}, &stop);
               }),
               "MCTS 的叶节点补搜也能取消");
        expect(cancelled([&] {
                   [[maybe_unused]] const auto ignored =
                       ai::detail::choose_graph(state, {}, nullptr, {}, &stop);
               }),
               "建图时能取消");
        expect(cancelled([&] {
                   [[maybe_unused]] const auto ignored =
                       ai::decide_move(state, ai::Level::Random, &stop);
               }),
               "已经取消的任务不进入算法分发");

        const std::atomic_bool active{false};
        for (const auto level : ai::kAllLevels) {
            expect(ai::decide_move(state, level, &active) == ai::decide_move(state, level),
                   "未取消时各档位与同步调用选步一致");
        }
    }

    return test_support::finish();
}
