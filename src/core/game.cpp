/// @file src/core/game.cpp
/// @brief 对局门面的实现：阶段校验与结算。

#include "game.h"

#include <array>
#include <optional>
#include <random>
#include <stdexcept>
#include <utility>

#include "board.h"
#include "dice.h"
#include "game_detail.h"
#include "game_state.h"
#include "rules.h"
#include "rules_detail.h"
#include "types.h"
#include "validation.h"

namespace core {

namespace {

/// @brief 在已经落子的副本上完成判胜、换手与清骰。
/// @note 结算顺序只在这里维护一份；校验版与 AI 热路径都调用它。
GameState settle_after_move(GameState next) {
    next.winner = rules::check_winner(next.board);
    if (next.winner == Side::None) {
        if (next.current_side == Side::Red) {
            next.current_side = Side::Blue;
        } else {
            next.current_side = Side::Red;
        }
        next.phase = Phase::ThrowingDice;
    } else {
        next.phase = Phase::GameOver;
    }
    next.current_dice = std::nullopt;
    return next;
}

}  // namespace

Phase thinking_phase_for(Side current, Side player1_side) noexcept {
    return current == player1_side ? Phase::Player1Thinking : Phase::Player2Thinking;
}

Game::Game() : Game(std::random_device{}()) {
}

Game::Game(std::uint32_t seed) : gen_(seed), seed_(seed) {
}

void Game::prepare_new_game(Side player1_side) {
    // 发起方必须是实际可下棋的一方；允许 None 会让后续 submit_layout 把
    // 所有提交都记到 player2_ready，游戏永远停在 LayOut。
    if (player1_side != Side::Red && player1_side != Side::Blue) {
        throw std::invalid_argument("player1_side 必须是红方或蓝方");
    }
    // 校验通过后再重置，失败时保留旧局（强异常保证）。
    game_state_ = GameState{};
    game_state_.player1_side = player1_side;
    game_state_.phase = Phase::LayOut;
    // 新局从种子起点重放；否则沿用上一局掷骰次数，rng_state() 与实际 gen_ 不一致。
    roll_count_ = 0;
    gen_.seed(seed_);
}

void Game::submit_layout(Side side, const std::array<int, Board::kChessCount>& layout) {
    // 只有布阵阶段可以提交；否则会在对局中途覆盖棋盘，甚至让 GameOver "复活"。
    if (game_state_.phase != Phase::LayOut) {
        throw std::logic_error("提交布阵要求处于布阵阶段");
    }
    if (game_state_.player1_side != Side::Red && game_state_.player1_side != Side::Blue) {
        throw std::logic_error("player1_side 尚未设置，无法记录布阵方");
    }
    if (side != Side::Red && side != Side::Blue) {
        throw std::invalid_argument("布阵方必须是红方或蓝方");
    }

    // 同侧只允许提交一次：再次提交会覆盖已摆好的棋子，ready 标志也会失真。
    const bool already_ready =
        (side == game_state_.player1_side) ? game_state_.player1_ready : game_state_.player2_ready;
    if (already_ready) {
        throw std::logic_error("该方提交过布阵，不能重复提交");
    }

    // setup_custom 内部会校验 side 与排列合法性，非法时抛异常且不修改状态。
    game_state_.board.setup_custom(side, layout);

    // 按"是否是我方"记录就绪标志，而不是按红蓝——AI 永远站在另一侧。
    if (side == game_state_.player1_side) {
        game_state_.player1_ready = true;
    } else {
        game_state_.player2_ready = true;
    }

    check_both_ready();
}

void Game::load_game(const GameState& game_state) {
    // 即使调用方来自 storage 也重新校验：非法局面在进入对局对象前被拒绝。
    require_valid_state(game_state);
    // 校验通过后才落盘到成员，失败时保留原局面（强异常保证）。
    game_state_ = game_state;
}

int Game::draw_dice() {
    return std::uniform_int_distribution<int>(1, kDiceFaceCount)(gen_);
}

void Game::roll_dice() {
    // 只有"等待掷骰"阶段可以掷骰；重复点击按钮或 UI 时序错乱都会走到这里。
    if (game_state_.phase != Phase::ThrowingDice) {
        throw std::logic_error("掷骰要求处于掷骰阶段");
    }
    // 阶段正确不代表当前方有效；None/未知阵营无法决定进入哪一方的思考阶段。
    if (game_state_.current_side != Side::Red && game_state_.current_side != Side::Blue) {
        throw std::logic_error("current_side 不是红方或蓝方，无法掷骰");
    }
    // std::uniform_int_distribution 的区间两端都包含，正好覆盖 1..kDiceFaceCount。
    game_state_.current_dice = draw_dice();
    ++roll_count_;
    game_state_.phase = thinking_phase_for(game_state_.current_side, game_state_.player1_side);
}

GameState apply_move_and_settle(const GameState& state, Pos from, Pos to) {
    // 非法走法在这里抛出，state 不受影响（apply_move 先校验后修改）。
    GameState next = state;
    const rules::RulesView view{next.board, state.current_side, state.current_dice};
    rules::apply_move(next.board, view, {from, to});
    return settle_after_move(std::move(next));
}

GameState detail::apply_legal_move_and_settle(const GameState& state, const Move& move) {
    GameState next = state;
    const rules::RulesView view{next.board, state.current_side, state.current_dice};
    rules::detail::apply_legal_move(next.board, view, move);
    return settle_after_move(std::move(next));
}

void Game::make_move(Pos from, Pos to) {
    // 走子只能发生在某一方的思考阶段。LayOut/ThrowingDice/GameOver 下若仍放行，
    // 会绕过"先掷骰再走子"的状态机，甚至终局后继续改棋盘。
    if (game_state_.phase != Phase::Player1Thinking &&
        game_state_.phase != Phase::Player2Thinking) {
        throw std::logic_error("走子要求处于某一方的思考阶段");
    }
    if (!game_state_.current_dice.has_value()) {
        throw std::logic_error("思考阶段缺少骰子点数，不能走子");
    }
    if (game_state_.current_side != Side::Red && game_state_.current_side != Side::Blue) {
        throw std::logic_error("current_side 不是红方或蓝方，不能走子");
    }
    // 结算顺序只在 settle_after_move 中维护一份，校验版与 AI 热路径共用。
    game_state_ = apply_move_and_settle(game_state_, from, to);
}

const GameState& Game::get_state() const {
    return game_state_;
}

std::uint32_t Game::seed() const noexcept {
    return seed_;
}

std::uint64_t Game::roll_count() const noexcept {
    return roll_count_;
}

RngState Game::rng_state() const noexcept {
    return RngState{seed_, roll_count_};
}

void Game::restore_rng_state(RngState rng) {
    // 已掷次数来自存档，必须先挡住离谱的值：重放是线性开销，手改出的
    // 十亿次会让读档卡死。
    if (rng.rolls > kMaxRollCount) {
        throw std::invalid_argument("已掷次数超出 0.." + std::to_string(kMaxRollCount));
    }
    seed_ = rng.seed;
    roll_count_ = rng.rolls;
    gen_ = std::mt19937(rng.seed);
    // std::uniform_int_distribution 可能消耗 1 或 2 个引擎输出，discard(rolls)
    // 并不等于掷 rolls 次；这里按同一 draw_dice 重放，才能得到存档时的骰序位置。
    for (std::uint64_t i = 0; i < rng.rolls; ++i) {
        [[maybe_unused]] const int ignored = draw_dice();
    }
}

void Game::check_both_ready() {
    // 只有布阵阶段才允许由"双方就绪"触发开局。否则 GameOver 之后再次提交
    // 会把阶段改回 ThrowingDice，让已经结束的对局复活。
    if (game_state_.phase != Phase::LayOut) {
        return;
    }
    if (game_state_.player1_ready && game_state_.player2_ready) {
        // 双方布阵完成后才开赛：进入掷骰阶段，先手固定为红方。
        game_state_.phase = Phase::ThrowingDice;
        game_state_.current_side = Side::Red;
    }
}

}  // namespace core
