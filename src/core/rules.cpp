/// @file src/core/rules.cpp
/// @brief 选子、走法校验与胜负判定的实现。

#include "rules.h"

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

// None 没有方向表：按“通过”处理，不额外编造方向错误。调用方在此之前
// 已因无棋子或无骰子被拒绝，这里只是兜底。
bool is_forward_step(Side side, int dx, int dy) noexcept {
    const auto* steps = steps_for(side);
    if (steps == nullptr) {
        return true;
    }
    for (const auto& step : *steps) {
        if (dx == step.first && dy == step.second) {
            return true;
        }
    }
    return false;
}

}  // namespace

std::vector<int> get_selectable_ids(const RulesView& view) {
    // 还没掷骰就没有可动棋子；返回空集合即可，调用方无需特判。
    if (!view.dice) {
        return {};
    }
    const int dice = *view.dice;
    const Side side = view.side;

    const auto ids =
        selectable_ids_for(dice, [&](int id) { return view.board.has_piece(side, id); });
    std::vector<int> result;
    for (int id : ids) {
        if (id != -1) {
            result.push_back(id);
        }
    }
    return result;
}

std::string check_move(const RulesView& view, Pos from, Pos to) {
    // 检查顺序刻意从"最基础的事实"到"最具体的规则"，保证错误文案尽量准确：
    // 越界 → 起点归属 → 是否可选 → 方向。
    if (!view.board.is_in_bounds(from) || !view.board.is_in_bounds(to)) {
        return "坐标超出棋盘范围";
    }

    const Piece& piece = view.board.at(from);
    if (piece.side != view.side) {
        return "起点不是己方棋子";
    }

    auto selectable = get_selectable_ids(view);
    bool is_selected = false;
    for (int id : selectable) {
        if (id == piece.id) {
            is_selected = true;
            break;
        }
    }
    if (!is_selected) {
        return "该棋子不可被移动";
    }

    int dx = static_cast<int>(to.x) - static_cast<int>(from.x);
    int dy = static_cast<int>(to.y) - static_cast<int>(from.y);

    // 每步只能走一格，且方向必须朝向对方半场；dx/dy 同时为 0 也会被这里拒绝。
    if (!is_forward_step(view.side, dx, dy)) {
        if (view.side == Side::Red) {
            return "红方只能向下、向右、向右下移动";
        }
        return "蓝方只能向上、向左、向左上移动";
    }

    // 到此为止没有检查 to 上有没有棋子：落点被占据是合法的，吃己方棋子同样合法。
    return "";
}

void LegalMoveList::push(const Move& move) noexcept {
    assert(count_ < static_cast<std::size_t>(kMaxLegalMoves));
    moves_[count_] = move;
    ++count_;
}

LegalMoveList collect_legal_moves(const RulesView& view) {
    LegalMoveList moves;
    const auto* steps = steps_for(view.side);
    if (steps == nullptr || !view.dice) {
        return moves;
    }

    const auto ids =
        selectable_ids_for(*view.dice, [&](int id) { return view.board.has_piece(view.side, id); });
    for (int id : ids) {
        if (id == -1) {
            continue;
        }
        const auto from = view.board.find_piece(view.side, id);
        if (!from) {
            continue;
        }
        for (const auto& step : *steps) {
            const int nx = static_cast<int>(from->x) + step.first;
            const int ny = static_cast<int>(from->y) + step.second;
            // 先把负坐标挡掉，避免负 int 转 size_t 后再依赖 is_in_bounds 的上界判断。
            if (nx < 0 || ny < 0 || nx >= static_cast<int>(core::Board::kSize) ||
                ny >= static_cast<int>(core::Board::kSize)) {
                continue;
            }
            const Pos to{static_cast<std::size_t>(nx), static_cast<std::size_t>(ny)};
            moves.push({*from, to});
        }
    }
    return moves;
}

void apply_move(Board& board, const RulesView& view, const Move& move) {
    // 再次校验而不是信任调用方：apply_move 是 public 接口，越界访问会直接崩。
    // 视图必须指向同一块棋盘，否则 check_move 检查的和实际修改的不是同一份状态；
    // 这里用运行期检查而非 assert，发布构建同样生效。
    if (&view.board != &board) {
        throw std::invalid_argument("执行着法时棋盘与视图不是同一份状态");
    }
    std::string err = check_move(view, move.from, move.to);
    if (!err.empty()) {
        throw std::invalid_argument(err);
    }

    detail::apply_legal_move(board, view, move);
}

namespace detail {

void apply_legal_move(Board& board, const RulesView& view, const Move& move) {
    assert(&view.board == &board);
    // 骰点是可选的：这里不靠 assert 兜底，发布构建里解引用空 optional 是未定义行为。
    if (!view.dice.has_value()) {
        throw std::invalid_argument("执行着法需要骰子点数");
    }
    assert(board.is_in_bounds(move.from));
    assert(board.is_in_bounds(move.to));

    const Piece piece = board.at(move.from);
    assert(piece.side == view.side);

    const auto ids =
        selectable_ids_for(*view.dice, [&](int id) { return board.has_piece(view.side, id); });
    bool selected = false;
    for (int id : ids) {
        selected = selected || id == piece.id;
    }
    assert(selected);

    assert(is_forward_step(view.side, static_cast<int>(move.to.x) - static_cast<int>(move.from.x),
                           static_cast<int>(move.to.y) - static_cast<int>(move.from.y)));

    board.at(move.to) = piece;
    board.at(move.from) = {Side::None, 0};
}

}  // namespace detail

Side check_winner(const Board& board) {
    // 先判"全灭"：允许吃己方的子，因此一方可能主动把自己吃光而判负。
    // 双方同时为 0 只可能来自手工构造的局面（走一步必有一枚棋子落格），
    // 这种局面没有胜者，返回 None 比按对称顺序判蓝方胜更说得通。
    // 一次扫盘拿到双方子数；判胜负是每条着法都要走的热路径，分开数会扫两遍。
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

    // 再判"抵达对方角"：红方目标 (4,4)，蓝方目标 (0,0)。
    // 双方同时占角只会来自手工构造的局面；与"双方同时全灭"一致，按无胜者处理，
    // 不因为检查顺序把胜利单方面判给红方。
    const bool red_corner = board.at({Board::kSize - 1, Board::kSize - 1}).side == Side::Red;
    const bool blue_corner = board.at({0, 0}).side == Side::Blue;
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
