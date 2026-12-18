/// @file src/core/rules.h
/// @brief 单步规则：选子、走法校验、走法枚举与胜负判定。
///
/// 规则只读取棋盘、行棋方与骰点，不读取阶段、胜者或布阵就绪标志；换手、清骰与
/// 阶段流转属于 core::Game。规则的完整说明见 docs/RULES.md。这里只保留三条调用方
/// 容易误解的口径：骰点不在场时按“小于点数的最大编号、大于点数的最小编号”降级选子；
/// 落点只要在棋盘内即可，吃己方棋子合法；胜负按全灭或占角判定。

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

/// @brief 按降级选择规则，从“编号是否存活”中选出本回合可动的编号。
/// @param dice 骰子点数 1..kDiceFaceCount；越界时返回 {-1, -1}
/// @param is_alive 接收编号 1..kPiecesPerSide，返回该编号是否还在场
/// @return 最多两个编号，-1 表示空位；同号在场时只返回该编号。
///         顺序与 get_selectable_ids 一致：先“小于点数的最大编号”，再“大于点数的最小编号”。
/// @note 这是选子规则的单一口径：get_selectable_ids 与 AI 的竞速分布表都调用它。
/// @note 不标 `noexcept`：`is_alive` 是调用方给的任意可调用对象，抛异常时应当继续上抛，
///       在这里声明 `noexcept` 会直接 terminate。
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

/// @brief 算出本回合可被选中移动的棋子编号集合。
/// @param view 只读；view.dice 为空时返回空集合
/// @return 合法编号集合
[[nodiscard]] std::vector<int> get_selectable_ids(const RulesView& view);

/// @brief 校验一步走法是否合法。
/// @param view 只读局面视图
/// @param from 起点；必须是当前方棋子且属于本回合可选编号
/// @param to 终点；只校验在棋盘内，不校验占位（允许吃己方棋子）
/// @return 合法返回空字符串；非法返回面向用户的中文原因，可直接展示
/// @note 不校验阶段：调用前应确保 view.dice 已设置
[[nodiscard]] std::string check_move(const RulesView& view, Pos from, Pos to);

/// @brief 一回合的全部合法着法；固定容量，避免枚举时分配堆内存。
///
/// 顺序是调用契约，不是实现细节：先按 selectable_ids_for 的编号顺序，再按
/// find_piece 找到的位置，最后按红/蓝方向表的顺序。AI 的固定种子决策依赖这个
/// 顺序；改动它会让基准结果和复现测试一起变化。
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

/// @brief 执行一步已经校验过的走子：落点被覆盖（即吃子），起点清空。
/// @param board 要被修改的棋盘
/// @param view 当前回合视图；`view.board` 必须引用同一个 `board`
/// @param move 待执行的着法
/// @throws std::invalid_argument check_move 判定非法时抛出，what() 为中文原因
/// @note 只改棋盘；换手、判胜、清骰由 core::apply_move_and_settle 负责。
void apply_move(Board& board, const RulesView& view, const Move& move);

/// @brief 判定棋盘是否已分出胜负。
/// @return 有唯一胜方时返回该方。未分胜负、双方全灭或双方同时占角都返回 Side::None。
/// @note 是否允许从该棋盘继续对局由 core::validate_state 检查。
[[nodiscard]] Side check_winner(const Board& board);

}  // namespace core::rules
