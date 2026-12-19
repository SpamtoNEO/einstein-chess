/// @file benchmarks/start_position.h
/// @brief 解析配对赛起点，每行一个已掷骰的局面，跳过空行和以 # 开头的行。
///
/// 格式为 `行棋方;棋盘;骰点`。行棋方写 red 或 blue，骰点取 1 到 6。
/// 棋盘按列列出 25 格，先写最左列的五格，从上到下。格间用逗号分隔，空格写 .，
/// 棋子写颜色和编号，如 r1 或 b6。下面的例子中红方掷出 1，可以一步进角。
/// `red;.,.,.,.,.,.,.,.,.,.,.,.,b6,.,.,.,.,.,r1,.,.,.,.,.,.;1`

#pragma once

#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/board.h"
#include "core/dice.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/types.h"
#include "match_text.h"

namespace benchmark {

/// @brief 一格棋子的文本形式：空为 `.`，否则是阵营字母加编号。
[[nodiscard]] inline std::string cell_text(const core::Piece& piece) {
    if (piece.side == core::Side::None) {
        return ".";
    }
    const char side = piece.side == core::Side::Red ? 'r' : 'b';
    return std::string(1, side) + std::to_string(piece.id);
}

/// @brief 把局面写成起始局面的一行。
[[nodiscard]] inline std::string format_start(const core::GameState& state) {
    std::string text = state.current_side == core::Side::Red ? "red;" : "blue;";
    for (std::size_t y = 0; y < core::Board::kSize; ++y) {
        for (std::size_t x = 0; x < core::Board::kSize; ++x) {
            if (!(y == 0 && x == 0)) {
                text += ',';
            }
            text += cell_text(state.board.at(core::Pos{x, y}));
        }
    }
    text += ';';
    text += std::to_string(state.current_dice.value_or(0));
    return text;
}

/// @brief 解析一格棋子。失败时返回 false，由调用方附上格号和原因。
[[nodiscard]] inline bool parse_cell(std::string_view token, core::Piece& piece) {
    if (token == ".") {
        piece = core::Piece{};
        return true;
    }
    if (token.size() != 2 || token[1] < '1' || token[1] - '0' > core::Board::kPiecesPerSide) {
        return false;
    }
    core::Side side = core::Side::None;
    if (token[0] == 'r') {
        side = core::Side::Red;
    } else if (token[0] == 'b') {
        side = core::Side::Blue;
    } else {
        return false;
    }
    piece = core::Piece{side, token[1] - '0'};
    return true;
}

/// @brief 按一行文本构造起点，并调用核心层校验局面。
/// @return 失败时返回 false，原因写入 error。仅在成功时使用 state。
[[nodiscard]] inline bool parse_start(std::string_view line, core::GameState& state,
                                      std::string& error) {
    const std::size_t first = line.find(';');
    const std::size_t second = first == std::string_view::npos ? first : line.find(';', first + 1);
    if (first == std::string_view::npos || second == std::string_view::npos) {
        error = "缺少分段：应为 <行棋方>;<25 格>;<骰点>";
        return false;
    }

    const std::string_view side_text = line.substr(0, first);
    core::Side side = core::Side::None;
    if (side_text == "red") {
        side = core::Side::Red;
    } else if (side_text == "blue") {
        side = core::Side::Blue;
    } else {
        error = "行棋方应为 red 或 blue";
        return false;
    }

    core::Board board;
    std::string_view cells = line.substr(first + 1, second - first - 1);
    if (!cells.empty() && cells.back() == ',') {
        error = "棋盘末尾有空字段";
        return false;
    }
    std::size_t cell_index = 0;
    while (!cells.empty() && cell_index < core::Board::kCellCount) {
        const std::size_t comma = cells.find(',');
        const std::string_view token = cells.substr(0, comma);
        core::Piece piece;
        if (!parse_cell(token, piece)) {
            error = "第 " + std::to_string(cell_index + 1) + " 格不是 . 或 [rb][1-6]";
            return false;
        }
        board.at(core::Pos{cell_index % core::Board::kSize, cell_index / core::Board::kSize}) =
            piece;
        ++cell_index;
        if (comma == std::string_view::npos) {
            cells = {};
        } else {
            cells = cells.substr(comma + 1);
        }
    }
    if (cell_index != core::Board::kCellCount) {
        error = "格子数不是 25（实际 " + std::to_string(cell_index) + "）";
        return false;
    }
    // 循环在棋盘填满时停止，仍需检查未消费的格子。
    if (!cells.empty()) {
        error = "格子数多于 25";
        return false;
    }

    const std::string_view dice_text = line.substr(second + 1);
    if (dice_text.size() != 1 || dice_text[0] < '1' || dice_text[0] - '0' > core::kDiceFaceCount) {
        error = "骰点应为 1~6";
        return false;
    }

    state = core::GameState{};
    state.board = board;
    state.player1_side = core::Side::Red;
    state.current_side = side;
    state.phase = core::Phase::Thinking;
    state.current_dice = dice_text[0] - '0';
    state.winner = core::Side::None;
    state.player1_ready = true;
    state.player2_ready = true;

    // 文本格式正确的局面仍可能有重号棋子或已经分出胜负。
    try {
        core::Game probe;
        probe.load_game(state);
    } catch (const std::exception& exception) {
        error = std::string("局面不合法: ") + exception.what();
        return false;
    }
    return true;
}

/// @brief 逐行向 states 追加起点，跳过空行和注释行。
/// @return 失败时返回 false 并写入 error，已追加的起点保留。
[[nodiscard]] inline bool load_starts(const std::string& path, std::vector<core::GameState>& states,
                                      std::string& error) {
    std::ifstream input{std::filesystem::u8path(path)};
    if (!input) {
        error = "无法读取起始局面文件: " + path;
        return false;
    }
    std::string line;
    std::size_t line_number = 0;
    while (read_match_line(input, line, line_number)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        core::GameState state;
        std::string reason;
        if (!parse_start(line, state, reason)) {
            error = path + " 第 " + std::to_string(line_number) + " 行: " + reason;
            return false;
        }
        states.push_back(state);
    }
    if (input.bad()) {
        error = "读取起始局面文件失败: " + path;
        return false;
    }
    if (states.empty()) {
        error = "起始局面文件里没有任何局面: " + path;
        return false;
    }
    return true;
}

}  // namespace benchmark
