/// @file src/core/validation.cpp
/// @brief 局面校验的实现。

#include "validation.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "board.h"
#include "rules.h"
#include "types.h"

namespace core {

namespace {

// 阵营值域（含 None）。
bool is_known_side(Side side) {
    return side == Side::None || side == Side::Red || side == Side::Blue;
}

bool is_playable_side(Side side) {
    return side == Side::Red || side == Side::Blue;
}

bool is_known_phase(Phase phase) {
    return phase == Phase::LayOut || phase == Phase::ThrowingDice ||
           phase == Phase::Player1Thinking || phase == Phase::Player2Thinking ||
           phase == Phase::GameOver;
}

void add_issue(std::vector<StateIssue>& issues, std::string field, std::string message) {
    issues.push_back(StateIssue{std::move(field), std::move(message)});
}

// 校验棋盘格：空格的 id 必须为 0；棋子编号 1~6 且同方不重复。
void validate_board(std::vector<StateIssue>& issues, const Board& board) {
    std::array<std::array<bool, Board::kChessCount + 1>, 2> seen{};

    for (std::size_t x = 0; x < Board::kSize; ++x) {
        for (std::size_t y = 0; y < Board::kSize; ++y) {
            const Piece& piece = board.at({x, y});

            if (piece.side == Side::None) {
                if (piece.id != 0) {
                    add_issue(issues, "board", "空格上的棋子编号必须为 0");
                }
                continue;
            }

            if (!is_playable_side(piece.side)) {
                add_issue(issues, "board", "棋盘上出现了未知阵营的棋子");
                continue;
            }

            if (piece.id < 1 || piece.id > Board::kChessCount) {
                add_issue(issues, "board", "棋子编号必须在 1~6 之间");
                continue;
            }

            const std::size_t side_index = piece.side == Side::Red ? 0 : 1;
            const std::size_t id_index = static_cast<std::size_t>(piece.id);
            if (seen[side_index][id_index]) {
                add_issue(issues, "board", "同一方出现了重复的棋子编号");
            } else {
                seen[side_index][id_index] = true;
            }
        }
    }

    if (board.count_pieces(Side::Red) > Board::kChessCount) {
        add_issue(issues, "board", "红方棋子数不能超过 6");
    }
    if (board.count_pieces(Side::Blue) > Board::kChessCount) {
        add_issue(issues, "board", "蓝方棋子数不能超过 6");
    }
}

}  // namespace

// 布阵阶段已就位的一方的棋形必须自洽：正好 6 枚、编号 1..6 各一次、且都落在本方布阵区。
// 不查会让残缺的布阵局面混过校验，读档后要么卡在布阵界面，要么进入不可能的棋形。
[[nodiscard]] Side opposite_side(Side side) {
    return side == Side::Red ? Side::Blue : Side::Red;
}

void validate_ready_layout(std::vector<StateIssue>& issues, const GameState& state, Side side) {
    const std::array<Pos, Board::kChessCount>& start = Board::start_positions(side);
    std::array<bool, Board::kChessCount> seen{};
    bool duplicate = false;
    bool outside_region = false;
    int count = 0;
    for (std::size_t x = 0; x < Board::kSize; ++x) {
        for (std::size_t y = 0; y < Board::kSize; ++y) {
            const Piece& piece = state.board.at({x, y});
            if (piece.side != side) {
                continue;
            }
            ++count;
            if (piece.id >= 1 && piece.id <= Board::kChessCount) {
                const auto slot = static_cast<std::size_t>(piece.id) - 1;
                if (seen[slot]) {
                    duplicate = true;
                }
                seen[slot] = true;
            }
            bool in_region = false;
            for (const Pos& cell : start) {
                if (cell.x == x && cell.y == y) {
                    in_region = true;
                    break;
                }
            }
            if (!in_region) {
                outside_region = true;
            }
        }
    }
    if (count != Board::kChessCount) {
        add_issue(issues, "board", "布阵阶段已就位一方的棋子必须正好 6 枚");
    }
    const bool complete_ids =
        std::all_of(seen.begin(), seen.end(), [](bool present) { return present; });
    if (duplicate || !complete_ids) {
        add_issue(issues, "board", "布阵阶段已就位一方的棋子编号必须是 1..6 各一次");
    }
    if (outside_region) {
        add_issue(issues, "board", "布阵阶段已就位一方的棋子必须落在本方布阵区");
    }
}

std::vector<StateIssue> validate_state(const GameState& state) {
    std::vector<StateIssue> issues;

    // 1. 先检查枚举值域，避免后面把越界值当作已知阵营使用。
    if (!is_known_phase(state.phase)) {
        add_issue(issues, "phase", "阶段值不在枚举范围内");
    }
    if (!is_known_side(state.player1_side)) {
        add_issue(issues, "player1_side", "发起方阵营不在枚举范围内");
    } else if (!is_playable_side(state.player1_side)) {
        add_issue(issues, "player1_side", "发起方必须是红方或蓝方");
    }
    if (!is_known_side(state.current_side)) {
        add_issue(issues, "current_side", "当前方阵营不在枚举范围内");
    }
    if (!is_known_side(state.winner)) {
        add_issue(issues, "winner", "胜者阵营不在枚举范围内");
    }

    // 2. 阶段与 current_side / current_dice 的对应关系。
    const bool thinking =
        state.phase == Phase::Player1Thinking || state.phase == Phase::Player2Thinking;

    switch (state.phase) {
        case Phase::LayOut:
            // 布阵阶段没有行棋方；双方都已就绪会让对局永远停在布阵界面。
            if (state.current_side != Side::None) {
                add_issue(issues, "current_side", "布阵阶段 current_side 必须为 None");
            }
            if (state.player1_ready && state.player2_ready) {
                add_issue(issues, "ready", "布阵阶段不能双方都已就绪");
            }
            // 已就位的一方棋形必须自洽，否则读档后会停在布阵界面或得到不可能的棋形。
            if (state.player1_ready && is_playable_side(state.player1_side)) {
                validate_ready_layout(issues, state, state.player1_side);
            }
            if (state.player2_ready && is_playable_side(state.player1_side)) {
                validate_ready_layout(issues, state, opposite_side(state.player1_side));
            }
            break;
        case Phase::ThrowingDice:
            if (!is_playable_side(state.current_side)) {
                add_issue(issues, "current_side", "掷骰阶段必须有且只有红/蓝当前方");
            }
            break;
        case Phase::Player1Thinking:
            if (state.current_side != state.player1_side) {
                add_issue(issues, "current_side", "Player1Thinking 阶段必须轮到 player1_side");
            }
            break;
        case Phase::Player2Thinking:
            if (!is_playable_side(state.current_side) || state.current_side == state.player1_side) {
                add_issue(issues, "current_side",
                          "Player2Thinking 阶段必须轮到另一方可实际行棋的阵营");
            }
            break;
        case Phase::GameOver:
            // 终局 current_side 只作展示用途，允许 None。
            break;
    }

    // 2b. 布阵完成后双方必须都标记就绪；否则对局永远停在布阵界面。
    if (state.phase != Phase::LayOut && (!state.player1_ready || !state.player2_ready)) {
        add_issue(issues, "ready", "非布阵阶段双方都必须已就绪");
    }

    // 3. 骰子：只有思考阶段允许有值，且必须是 1..kDiceFaceCount。
    if (state.current_dice.has_value()) {
        const int dice = *state.current_dice;
        if (dice < 1 || dice > kDiceFaceCount) {
            add_issue(issues, "current_dice", "骰子点数超出合法范围");
        }
        if (!thinking) {
            add_issue(issues, "current_dice", "只有思考阶段可以携带骰子点数");
        }
    } else if (thinking) {
        add_issue(issues, "current_dice", "思考阶段必须有骰子点数");
    }

    // 4. winner 与阶段：未终局不能有胜者，终局必须有胜者。
    if (state.phase == Phase::GameOver) {
        if (!is_playable_side(state.winner)) {
            add_issue(issues, "winner", "终局必须记录红方或蓝方胜者");
        }
    } else if (state.winner != Side::None) {
        add_issue(issues, "winner", "非终局阶段不能记录胜者");
    }

    // 5. 棋盘本身的数据合法性。
    validate_board(issues, state.board);

    const int red_count = state.board.count_pieces(Side::Red);
    const int blue_count = state.board.count_pieces(Side::Blue);

    // 6. 棋盘与阶段/胜负的一致性。LayOut 允许空棋盘；终局双方都 0 子会单独报错，
    // 进行中的阶段则要求双方都至少有一枚棋子。
    if (state.phase == Phase::GameOver) {
        if (red_count == 0 && blue_count == 0) {
            add_issue(issues, "board", "终局不能双方都没有棋子");
        }
        const Side actual = rules::check_winner(state.board);
        if (is_playable_side(state.winner) && actual != state.winner) {
            add_issue(issues, "winner", "记录的胜者与棋盘上的胜负条件不一致");
        }
    } else if (state.phase != Phase::LayOut) {
        if (red_count == 0 || blue_count == 0) {
            add_issue(issues, "board", "非终局阶段双方都必须至少有一枚棋子");
        }
        const Side actual = rules::check_winner(state.board);
        if (actual != Side::None) {
            add_issue(issues, "winner", "棋盘已经满足胜利条件，但阶段不是 GameOver");
        }
    }

    return issues;
}

void require_valid_state(const GameState& state) {
    const std::vector<StateIssue> issues = validate_state(state);
    if (issues.empty()) {
        return;
    }

    std::string message = "局面状态不合法";
    for (const StateIssue& issue : issues) {
        message += "\n- ";
        message += issue.field;
        message += ": ";
        message += issue.message;
    }
    throw std::invalid_argument(message);
}

}  // namespace core
