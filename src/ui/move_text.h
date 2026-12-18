/// @file src/ui/move_text.h
/// @brief CLI 和 GUI 共用的走子文字，使用落子前的棋子信息。

#pragma once

#include <string>

#include "core/game.h"

namespace ui {

/// @brief 生成一手记录，手号和骰点由各界面按空间安排。
[[nodiscard]] inline std::string move_text(const core::MoveRecord& record, core::Side human) {
    const auto piece_name = [](core::Piece piece) {
        return (piece.side == core::Side::Red ? "R" : "B") + std::to_string(piece.id);
    };
    const auto position = [](core::Pos pos) {
        return "(" + std::to_string(pos.x) + "," + std::to_string(pos.y) + ")";
    };
    std::string text = record.piece.side == human ? "你 " : "电脑 ";
    text += piece_name(record.piece) + " " + position(record.move.from) + "→" +
            position(record.move.to);
    if (record.captured.side != core::Side::None) {
        text += " 吃 " + piece_name(record.captured);
    }
    return text;
}

}  // namespace ui
