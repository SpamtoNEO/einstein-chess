/// @file src/core/rules.h
/// @brief 单步规则：选子、走法校验、走法枚举与胜负判定。
///
/// 规则层只看棋盘、行棋方和骰点。Game 负责阶段检查、换手和清骰。

#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "board.h"
#include "dice.h"
#include "rules_view.h"
#include "types.h"

namespace core::rules {

/// 红方和蓝方各自要抵达的目标角。
inline constexpr Pos kRedGoal{Board::kSize - 1, Board::kSize - 1};
inline constexpr Pos kBlueGoal{0, 0};

/// @brief 每个棋子可以尝试的走子方向数（下/右/右下或上/左/左上）。
inline constexpr int kDirectionsPerPiece = 3;

/// @brief 一个回合最多可选的棋子数：小于骰点的最大编号 + 大于骰点的最小编号。
inline constexpr int kMaxSelectablePieces = 2;

/// @brief 一回合最多生成的合法着法数。
inline constexpr int kMaxLegalMoves = kDirectionsPerPiece * kMaxSelectablePieces;

static_assert(kDiceFaceCount == Board::kPiecesPerSide, "当前选子规则要求骰点与棋子编号一一对应");

/// @brief 规则枚举与 AI 共用的选子逻辑。is_alive(id) 表示该编号是否还在场。
/// @return 同号在场时放在第一项。否则两项分别取较小、较大方向上最近的编号。
///         缺少的编号用 -1 表示，骰点越界时两项均为 -1。
/// @note is_alive 抛出的异常原样传给调用方。
template <typename IsAlive>
[[nodiscard]] std::array<int, kMaxSelectablePieces> selectable_ids_for(int dice,
                                                                       IsAlive&& is_alive) {
    std::array<int, kMaxSelectablePieces> result{-1, -1};
    if (dice < 1 || dice > kDiceFaceCount) {
        return result;
    }
    if (is_alive(dice)) {
        result[0] = dice;
        return result;
    }
    for (int i = dice - 1; i >= 1; --i) {
        if (is_alive(i)) {
            result[0] = i;
            break;
        }
    }
    for (int i = dice + 1; i <= Board::kPiecesPerSide; ++i) {
        if (is_alive(i)) {
            result[1] = i;
            break;
        }
    }
    return result;
}

/// @brief 按 selectable_ids_for 的顺序返回可选编号，未掷骰时返回空列表。
[[nodiscard]] std::vector<int> get_selectable_ids(const RulesView& view);

/// @brief 检查棋子归属、选子资格、步长、方向和边界，允许吃己方棋子。
/// @return 合法返回空字符串，非法返回可直接展示的中文原因。
/// @note 不检查对局阶段，缺少骰点时没有可选棋子。
[[nodiscard]] std::string check_move(const RulesView& view, Pos from, Pos to);

/// @brief 固定容量的合法走法列表，枚举时无需在堆上分配。
/// @note 先按可选编号、再按阵营方向表枚举。改变顺序会影响固定种子的抽签结果。
class LegalMoveList {
public:
    using const_iterator = std::array<Move, kMaxLegalMoves>::const_iterator;

    /// @brief 按下标读取；调用方必须保证 index < size()。
    [[nodiscard]] const Move& operator[](std::size_t index) const noexcept {
        return moves_[index];
    }

    [[nodiscard]] std::size_t size() const noexcept {
        return count_;
    }

    [[nodiscard]] bool empty() const noexcept {
        return count_ == 0;
    }

    [[nodiscard]] const_iterator begin() const noexcept {
        return moves_.begin();
    }

    [[nodiscard]] const_iterator end() const noexcept {
        return moves_.begin() + count_;
    }

private:
    friend LegalMoveList collect_legal_moves(const RulesView& view);
    friend LegalMoveList collect_moves_from(Side side, Pos from);

    /// @brief 按方向表顺序追加一枚棋子的所有走法。
    void append_from(Side side, Pos from) noexcept;

    std::array<Move, kMaxLegalMoves> moves_{};
    std::size_t count_{};
};

/// @brief 枚举当前回合方的全部合法着法。
/// @param view 只读局面视图
/// @return 固定容量列表；未掷骰、行棋方无效或当前方没有棋子时为空
/// @note 不校验阶段；顺序契约见 LegalMoveList。
[[nodiscard]] LegalMoveList collect_legal_moves(const RulesView& view);

/// @brief 枚举指定阵营从某格出发的走法，仅检查方向和边界。
/// @note 调用方已确认该格有可选棋子。按骰点选子请用 collect_legal_moves。
[[nodiscard]] LegalMoveList collect_moves_from(Side side, Pos from);

/// @brief 校验并执行一步走子。落点原有的棋子会被吃掉，起点清空。
/// @param board 要被修改的棋盘
/// @param view 当前回合视图；`view.board` 必须引用同一个 `board`
/// @param move 待执行的着法
/// @throws std::invalid_argument 视图引用了另一块棋盘，或 check_move 判定走法非法。
/// @note 只改棋盘；换手、判胜、清骰由 core::apply_move_and_settle 负责。
void apply_move(Board& board, const RulesView& view, const Move& move);

/// @brief 判定棋盘是否已分出胜负。
/// @return 有唯一胜方时返回该方。未分胜负、双方全灭或双方同时占角都返回 Side::None。
/// @note 是否允许从该棋盘继续对局由 core::validate_state 检查。
[[nodiscard]] Side check_winner(const Board& board);

}  // namespace core::rules
