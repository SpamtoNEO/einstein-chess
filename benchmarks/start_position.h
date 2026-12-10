/// @file benchmarks/start_position.h
/// @brief 起始局面的文本形式：从指定局面开局的匹配实验用。
///
/// 一行一个局面，三段用分号隔开：`<行棋方>;<25 格>;<骰点>`。
/// 行棋方是 `red` 或 `blue`；25 格按行优先（先 y=0 整行，再 y=1）用逗号分隔，
/// 每格是 `.`（空）或 `[rb][1-6]`（如 `r1`、`b6`）；骰点是 1~6。
/// 例：`red;r1,.,.,.,.,.,.,b6,.,.,...,r4,b2;4`（中间省略的格都是 `.`）。
///
/// 这些行只描述"轮到谁、棋盘什么样、掷出几点"，不描述阶段：加载后阶段由
/// `core::thinking_phase_for` 决定，双方布阵标记都视为已完成。

#pragma once

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/board.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/types.h"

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

/// @brief 解析一格棋子；失败时返回 false 并写原因。
[[nodiscard]] inline bool parse_cell(std::string_view token, core::Piece& piece) {
    if (token == ".") {
        piece = core::Piece{};
        return true;
    }
    if (token.size() != 2 || token[1] < '1' || token[1] > '6') {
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

/// @brief 解析一行起始局面。
/// @param line 一行文本（不含换行）
/// @param[out] state 解析结果
/// @param[out] error 失败原因
/// @return 成功返回 true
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
    // 循环在凑满 25 格后退出，多出来的格子必须报错而不是静默丢弃：
    // 否则"多写一段"的行会被当成合法局面，复现时对不上。
    if (!cells.empty()) {
        error = "格子数多于 25";
        return false;
    }

    const std::string_view dice_text = line.substr(second + 1);
    if (dice_text.size() != 1 || dice_text[0] < '1' || dice_text[0] > '6') {
        error = "骰点应为 1~6";
        return false;
    }

    state = core::GameState{};
    state.board = board;
    state.player1_side = core::Side::Red;
    state.current_side = side;
    state.phase = core::thinking_phase_for(side, state.player1_side);
    state.current_dice = dice_text[0] - '0';
    state.winner = core::Side::None;
    state.player1_ready = true;
    state.player2_ready = true;

    // 交给 core 复验：棋子数量、阶段与骰点是否自洽都在这里兜底。
    try {
        core::Game probe;
        probe.load_game(state);
    } catch (const std::exception& exception) {
        error = std::string("局面不合法: ") + exception.what();
        return false;
    }
    return true;
}

/// @brief 读取起始局面文件；空行与 `#` 开头的行跳过。
/// @param path 文件路径
/// @param[out] states 读到的局面
/// @param[out] error 失败原因（含行号）
/// @return 成功返回 true
[[nodiscard]] inline bool load_starts(const std::string& path, std::vector<core::GameState>& states,
                                      std::string& error) {
    // 用 filesystem::path 构造：MSVC 窄字符流按 ANSI 解释路径，非 ASCII 路径会打不开。
    std::ifstream input{std::filesystem::path(path)};
    if (!input) {
        error = "无法读取起始局面文件: " + path;
        return false;
    }
    std::string line;
    int line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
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
    if (states.empty()) {
        error = "起始局面文件里没有任何局面: " + path;
        return false;
    }
    return true;
}

}  // namespace benchmark
