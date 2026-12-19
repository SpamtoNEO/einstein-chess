/// @file src/core/rules.cpp
/// @brief 选子、走法校验与胜负判定的实现。

#include "rules.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "rules_detail.h"

namespace core::rules {

namespace {

// 双方的三个合法方向；collect_legal_moves 与 apply_legal_move 共用，避免规则重复。
constexpr std::array<std::pair<int, int>, kDirectionsPerPiece> kRedSteps{{{1, 0}, {0, 1}, {1, 1}}};
constexpr std::array<std::pair<int, int>, kDirectionsPerPiece> kBlueSteps{
    {{-1, 0}, {0, -1}, {-1, -1}}};

const std::array<std::pair<int, int>, kDirectionsPerPiece>* steps_for(Side side) noexcept {
    if (side == Side::Red) {
        return &kRedSteps;
    }
    if (side == Side::Blue) {
        return &kBlueSteps;
    }
    return nullptr;
}

// 只有红蓝双方有合法步进方向。
bool is_forward_step(Side side, int dx, int dy) noexcept {
    const auto* steps = steps_for(side);
    if (steps == nullptr) {
        return false;
    }
    for (const auto& step : *steps) {
        if (dx == step.first && dy == step.second) {
            return true;
        }
    }
    return false;
}

// 内部保留两个候选位置，空位为 -1。对外列出可选棋子时才去掉空位。
std::array<int, kMaxSelectablePieces> selectable_slots(const RulesView& view) {
    return selectable_ids_for(view.dice.value_or(0),
                              [&](int id) { return view.board.has_piece(view.side, id); });
}

bool is_selectable(const RulesView& view, int id) {
    const auto ids = selectable_slots(view);
    return id > 0 && std::find(ids.begin(), ids.end(), id) != ids.end();
}

}  // namespace

std::vector<int> get_selectable_ids(const RulesView& view) {
    std::vector<int> result;
    for (int id : selectable_slots(view)) {
        if (id != -1) {
            result.push_back(id);
        }
    }
    return result;
}

std::string check_move(const RulesView& view, Pos from, Pos to) {
    // 先验坐标再读取棋格，多个条件同时不满足时只报告第一处原因。
    if (!view.board.is_in_bounds(from) || !view.board.is_in_bounds(to)) {
        return "坐标超出棋盘范围";
    }

    if (!is_playable_side(view.side)) {
        return "行棋方必须是红方或蓝方";
    }
    const auto& piece = view.board.at(from);
    if (piece.side != view.side) {
        return "起点不是己方棋子";
    }

    if (!is_selectable(view, piece.id)) {
        return "该棋子不可被移动";
    }

    const int dx = static_cast<int>(to.x) - static_cast<int>(from.x);
    const int dy = static_cast<int>(to.y) - static_cast<int>(from.y);

    // 方向表同时限制步长，原地不动也会被拒绝。
    if (!is_forward_step(view.side, dx, dy)) {
        if (view.side == Side::Red) {
            return "红方只能向下、向右、向右下移动";
        }
        return "蓝方只能向上、向左、向左上移动";
    }

    // 到此为止没有检查 to 上有没有棋子：落点被占据是合法的，吃己方棋子同样合法。
    return "";
}

void LegalMoveList::append_from(Side side, Pos from) noexcept {
    const auto* steps = steps_for(side);
    if (steps == nullptr || from.x >= Board::kSize || from.y >= Board::kSize) {
        return;
    }
    for (const auto& step : *steps) {
        const int nx = static_cast<int>(from.x) + step.first;
        const int ny = static_cast<int>(from.y) + step.second;
        // 先把负坐标挡掉，避免负 int 转 size_t 后再依赖上界判断。
        if (nx < 0 || ny < 0 || nx >= static_cast<int>(Board::kSize) ||
            ny >= static_cast<int>(Board::kSize)) {
            continue;
        }
        assert(count_ < moves_.size());
        moves_[count_++] = {from, {static_cast<std::size_t>(nx), static_cast<std::size_t>(ny)}};
    }
}

LegalMoveList collect_moves_from(Side side, Pos from) {
    LegalMoveList moves;
    moves.append_from(side, from);
    return moves;
}

LegalMoveList collect_legal_moves(const RulesView& view) {
    LegalMoveList moves;
    if (!is_playable_side(view.side)) {
        return moves;
    }

    for (int id : selectable_slots(view)) {
        if (id == -1) {
            continue;
        }
        if (const auto from = view.board.find_piece(view.side, id)) {
            moves.append_from(view.side, *from);
        }
    }
    return moves;
}

namespace {

void apply_legal_move(Board& board, const RulesView& view, const Move& move) {
    assert(&view.board == &board);
    // 发布构建也要拒绝缺失骰点的视图。
    if (!view.dice.has_value()) {
        throw std::invalid_argument("执行着法需要骰子点数");
    }
    assert(board.is_in_bounds(move.from));
    assert(board.is_in_bounds(move.to));

    const auto piece = board.at(move.from);
    assert(piece.side == view.side);

    assert(is_selectable(view, piece.id));

    assert(is_forward_step(view.side, static_cast<int>(move.to.x) - static_cast<int>(move.from.x),
                           static_cast<int>(move.to.y) - static_cast<int>(move.from.y)));

    board.at(move.to) = piece;
    board.at(move.from) = {Side::None, 0};
}

}  // namespace

void apply_move(Board& board, const RulesView& view, const Move& move) {
    // 校验和落子必须作用于同一块棋盘，发布构建也检查引用是否一致。
    if (&view.board != &board) {
        throw std::invalid_argument("执行着法时棋盘与视图不是同一份状态");
    }
    const std::string err = check_move(view, move.from, move.to);
    if (!err.empty()) {
        throw std::invalid_argument(err);
    }

    apply_legal_move(board, view, move);
}

Side detail::apply_legal_move_and_check_winner(Board& board, const RulesView& view,
                                               const Move& move) {
    const auto captured = board.at(move.to).side;
    apply_legal_move(board, view, move);

    // 落子前双方都还有棋。自吃后移动的棋子仍在，只有吃对手或进角才可能分出胜负。
    const Pos goal = view.side == Side::Red ? kRedGoal : kBlueGoal;
    if (move.to == goal || captured == opposite_side(view.side)) {
        return check_winner(board);
    }
    return Side::None;
}

Side check_winner(const Board& board) {
    // 吃己方棋子后，移动的棋子仍在棋盘上。正常对局中只有对手能吃掉最后一枚。
    // 一次扫盘统计双方子数，手工构造的空盘按无胜者处理。
    const auto [red_count, blue_count] = board.count_both_pieces();
    if (red_count == 0 && blue_count == 0) {
        return Side::None;
    }
    if (red_count == 0) {
        return Side::Blue;
    }
    if (blue_count == 0) {
        return Side::Red;
    }

    // 手工局面可能同时占角。两边一起判断，避免检查顺序决定胜方。
    const bool red_corner = board.at(kRedGoal).side == Side::Red;
    const bool blue_corner = board.at(kBlueGoal).side == Side::Blue;
    if (red_corner && blue_corner) {
        return Side::None;
    }
    if (red_corner) {
        return Side::Red;
    }
    if (blue_corner) {
        return Side::Blue;
    }

    return Side::None;
}

}  // namespace core::rules
