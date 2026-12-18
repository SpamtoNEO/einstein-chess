/// @file tests/core/state_validation_test.cpp
/// @brief 局面校验回归：字段各自合法、组合起来却不可能来自正常对局的局面必须被拒绝。
///
/// 关注点是“入口是否拒绝”，不是具体文案：validate_state 负责收集问题，
/// Game::load_game 与 require_valid_state 负责把它们变成异常。正常夹具
/// （空棋盘布阵、部分布阵、终局）必须继续通过，避免校验器误伤。

#include <array>
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/board.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/types.h"
#include "core/validation.h"
#include "test_support.h"

using test_support::expect;

namespace {

/// @brief 一个正常的人类（红方）思考局面：棋盘上各有一枚棋子，骰子为 3。
core::GameState make_thinking_state() {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::Red;
    state.phase = core::Phase::Thinking;
    state.current_dice = 3;
    state.player1_ready = true;
    state.player2_ready = true;
    state.board.at({0, 0}) = {core::Side::Red, 1};
    state.board.at({4, 4}) = {core::Side::Blue, 1};
    return state;
}

/// @brief 正常布阵阶段：允许空/部分棋盘、current_side=None、ready 不一致。
core::GameState make_layout_state() {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::None;
    state.phase = core::Phase::LayOut;
    state.player1_ready = false;
    state.player2_ready = true;
    state.board.at({0, 0}) = {core::Side::Red, 1};
    state.board.at({1, 1}) = {core::Side::Red, 2};
    // 已就位的一方必须棋形完整：蓝方 6 子全部落在本方布阵区。
    state.board.setup_custom(core::Side::Blue, {1, 2, 3, 4, 5, 6});
    return state;
}

/// @brief 正常终局：蓝方占 (0,0) 获胜，current_side=None、无骰子。
core::GameState make_game_over_state() {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::None;
    state.phase = core::Phase::GameOver;
    state.winner = core::Side::Blue;
    state.player1_ready = true;
    state.player2_ready = true;
    state.board.at({0, 0}) = {core::Side::Blue, 1};
    state.board.at({0, 1}) = {core::Side::Red, 2};
    state.board.at({4, 4}) = {core::Side::Blue, 3};
    return state;
}

/// @brief 断言 state 至少产生一条 field 对应的问题。
void expect_issue(const core::GameState& state, std::string_view field, std::string_view what) {
    const std::vector<core::StateIssue> issues = core::validate_state(state);
    bool found = false;
    for (const core::StateIssue& issue : issues) {
        if (issue.field == field) {
            found = true;
        }
    }
    expect(found, std::string(what) + " (field=" + std::string(field) + ")");
}

/// @brief 断言 state 没有任何问题。
void expect_valid(const core::GameState& state, std::string_view what) {
    expect(core::validate_state(state).empty(), what);
}

/// @brief Game::load_game 是否以 invalid_argument 拒绝该状态。
bool load_throws(const core::GameState& state) {
    try {
        core::Game game;
        game.load_game(state);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void check_valid_states() {
    // 正常状态必须全部通过，特别是空/部分棋盘的 LayOut 与无骰子的终局。
    expect_valid(make_thinking_state(), "正常的思考局面通过校验");
    expect_valid(make_layout_state(), "部分布阵的布阵局面通过校验");
    expect_valid(make_game_over_state(), "正常终局通过校验");

    {
        core::GameState empty_layout;
        empty_layout.player1_side = core::Side::Red;
        empty_layout.current_side = core::Side::None;
        empty_layout.phase = core::Phase::LayOut;
        expect_valid(empty_layout, "空棋盘的布阵局面通过校验");
    }
}

void check_player_side() {
    // player1_side 不能是 None。
    core::GameState state = make_thinking_state();
    state.player1_side = core::Side::None;
    expect_issue(state, "player1_side", "player1_side 为 None 被拒绝");
}

void check_rolling_side() {
    // 掷骰阶段必须有可实际行棋的当前方。
    core::GameState state = make_thinking_state();
    state.phase = core::Phase::ThrowingDice;
    state.current_side = core::Side::None;
    state.current_dice = std::nullopt;
    expect_issue(state, "current_side", "掷骰阶段缺少当前方被拒绝");
}

void check_thinking_side() {
    // 思考阶段允许任一实际阵营走子。
    core::GameState state = make_thinking_state();
    state.current_side = core::Side::Blue;
    expect_valid(state, "发起方是红方时允许蓝方思考");
    state.current_side = core::Side::None;
    expect_issue(state, "current_side", "思考阶段缺少当前方被拒绝");
}

void check_unknown_phase() {
    // 存档中的另一方思考编码不属于内存阶段。
    core::GameState state = make_thinking_state();
    state.phase = static_cast<core::Phase>(core::kOtherThinkingCode);
    expect_issue(state, "phase", "拒绝未定义的阶段值");
}

void check_dice_by_phase() {
    // 思考阶段不能缺骰子；非思考阶段不能带骰子。
    {
        core::GameState state = make_thinking_state();
        state.current_dice = std::nullopt;
        expect_issue(state, "current_dice", "思考阶段缺少骰子被拒绝");
    }
    {
        core::GameState state = make_thinking_state();
        state.phase = core::Phase::ThrowingDice;
        expect_issue(state, "current_dice", "掷骰阶段带骰子被拒绝");
    }
}

void check_winner_by_phase() {
    // winner 与阶段必须一致。
    {
        core::GameState state = make_game_over_state();
        state.winner = core::Side::None;
        expect_issue(state, "winner", "终局没有胜者被拒绝");
    }
    {
        core::GameState state = make_thinking_state();
        state.winner = core::Side::Red;
        expect_issue(state, "winner", "非终局带胜者被拒绝");
    }
    {
        core::GameState state = make_game_over_state();
        state.winner = core::Side::Red;  // 棋盘实际是蓝方占角
        expect_issue(state, "winner", "终局胜者与棋盘不符被拒绝");
    }
}

void check_premature_win() {
    core::GameState state = make_thinking_state();
    state.board.at({0, 0}) = {};
    state.board.at({0, 1}) = {core::Side::Blue, 1};
    state.board.at({4, 4}) = {core::Side::Red, 1};
    expect_issue(state, "winner", "思考阶段一方已占角被拒绝");

    // 同时占角没有唯一胜者，但也不能继续对局。
    state.board.at({0, 1}) = {};
    state.board.at({0, 0}) = {core::Side::Blue, 1};
    expect_issue(state, "winner", "思考阶段双方都占角被拒绝");
    state.phase = core::Phase::ThrowingDice;
    state.current_dice.reset();
    expect(load_throws(state), "掷骰阶段不能载入双方都占角的局面");
}

void check_piece_numbers() {
    // 棋盘数据本身：重复编号、越界编号、超过 6 子。
    {
        core::GameState state = make_thinking_state();
        state.board.at({0, 1}) = {core::Side::Red, 1};
        expect_issue(state, "board", "同方重复编号被拒绝");
    }
    {
        core::GameState state = make_thinking_state();
        state.board.at({0, 1}) = {core::Side::Red, 7};
        expect_issue(state, "board", "编号超出 1~6 被拒绝");
    }
    {
        core::GameState state = make_thinking_state();
        state.board = core::Board{};
        // 7 枚红子：1..6 各一枚，再重复一枚 1；坐标必须都在棋盘内。
        constexpr std::array<core::Pos, 7> kPositions{{
            {0, 0},
            {0, 1},
            {0, 2},
            {0, 3},
            {1, 0},
            {1, 1},
            {1, 2},
        }};
        for (std::size_t i = 0; i < kPositions.size(); ++i) {
            const int id = (i < 6) ? static_cast<int>(i + 1) : 1;
            state.board.at(kPositions[i]) = {core::Side::Red, id};
        }
        expect_issue(state, "board", "单方超过 6 枚棋子被拒绝");
    }
}

void check_empty_board() {
    // 非终局空棋盘与双方都空的终局都必须拒绝。
    {
        core::GameState state = make_thinking_state();
        state.board = core::Board{};
        expect_issue(state, "board", "非布阵阶段的空棋盘被拒绝");
    }
    {
        core::GameState state;
        state.player1_side = core::Side::Red;
        state.current_side = core::Side::None;
        state.phase = core::Phase::GameOver;
        state.winner = core::Side::Blue;
        expect_issue(state, "board", "双方皆空的终局被拒绝");
    }
}

void check_load_game() {
    // Game::load_game 是真正的入口：合法状态不抛，非法状态抛 invalid_argument。
    {
        bool loaded = true;
        try {
            core::Game game;
            game.load_game(make_thinking_state());
        } catch (const std::exception&) {
            loaded = false;
        }
        expect(loaded, "load_game 接受合法局面");
    }
    {
        core::GameState state = make_thinking_state();
        state.player1_side = core::Side::None;
        expect(load_throws(state), "load_game 拒绝非法局面");
    }
}

void check_validation_exception() {
    // require_valid_state 的异常路径确实会被触发。
    core::GameState state = make_thinking_state();
    state.current_dice.reset();
    bool threw = false;
    try {
        core::require_valid_state(state);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "require_valid_state 对非法局面抛异常");
}

void check_layout_flags() {
    // 布阵阶段不能有当前行棋方，也不能双方都已就绪：双方都就绪却仍停在
    // 布阵，界面没有任何路径再触发开赛。
    {
        core::GameState state = make_layout_state();
        state.current_side = core::Side::Red;
        expect_issue(state, "current_side", "布阵阶段带当前方被拒绝");
    }
    {
        core::GameState state = make_layout_state();
        state.player1_ready = true;  // make_layout_state 的 player2_ready 已是 true
        expect_issue(state, "ready", "布阵阶段双方都已就绪被拒绝");
        expect(load_throws(state), "load_game 拒绝双方都已就绪的布阵局面");
    }
}

void check_ready_pieces() {
    // 已就位一方的棋形必须自洽：子数、编号、布阵区。
    {
        core::GameState state = make_layout_state();
        state.board.at({4, 4}) = core::Piece{};
        expect_issue(state, "board", "已就位一方少一个子被拒绝");
    }
    {
        core::GameState state = make_layout_state();
        state.board.at({2, 2}) = state.board.at({4, 4});
        state.board.at({4, 4}) = {};
        expect(state.board.count_pieces(core::Side::Blue) == core::Board::kPiecesPerSide,
               "移到布阵区外后仍有完整的六枚蓝子");
        expect_issue(state, "board", "已就位一方有子落在布阵区外被拒绝");
    }
    {
        core::GameState state = make_layout_state();
        state.board.at({4, 4}) = core::Piece{core::Side::Blue, 2};
        expect_issue(state, "board", "已就位一方编号重复被拒绝");
    }
}

}  // namespace

int main() {
    check_valid_states();
    check_player_side();
    check_rolling_side();
    check_thinking_side();
    check_unknown_phase();
    check_dice_by_phase();
    check_winner_by_phase();
    check_premature_win();
    check_piece_numbers();
    check_empty_board();
    check_load_game();
    check_validation_exception();
    check_layout_flags();
    check_ready_pieces();
    return test_support::finish();
}
