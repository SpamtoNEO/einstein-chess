/// @file src/core/game.h
/// @brief 对局门面：把阶段约束与规则判定组装成操作。

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <vector>

#include "game_state.h"
#include "types.h"

namespace core {

/// @brief 一局骰子随机流的快照：种子与已经掷骰的次数。
/// @note 存档同时记录这两项，读档后按同样次数重放掷骰即可得到与存档时相同的下一掷，
///       读档续玩因此与存档前完全一致。
struct RngState {
    std::uint32_t seed{};   ///< 骰子随机源的种子
    std::uint64_t rolls{};  ///< 本局构造以来已经掷骰的次数
};

/// @brief 已掷次数的上限；超过它说明数据被手改过（正常对局远达不到）。
inline constexpr std::uint64_t kMaxRollCount = 1000000;

/// @brief 历史起点。正常开局从双方布阵完成时开始，现场快照也可以从中途开始。
struct GameSnapshot {
    GameState state;
    RngState rng;
};

/// @brief 已经走完的一手。棋子信息从落子前的棋盘取得，只供显示，不写入存档。
struct MoveRecord {
    int dice{};
    Move move{};
    Piece piece{};
    Piece captured{};  ///< 空格用 Side::None 表示，允许吃己方棋子。
};

/// @brief 所有棋子到目标角的曼哈顿距离之和每手至少减一。按每枚棋子都在最远角取保守上界。
inline constexpr std::size_t kMaxMoves = 2 * Board::kPiecesPerSide * 2 * (Board::kSize - 1);

/// @brief 对局门面：持有当前局面、骰子随机流和已走的棋。
///
/// CLI 和 GUI 通过 Game 推进对局。Botzone 每次从请求重建 GameState，直接交给 AI。
/// 操作时序错误抛 std::logic_error，参数非法抛 std::invalid_argument。
class Game {
public:
    /// @brief 构造一局默认状态：空盘、LayOut 阶段，种子取自 std::random_device。
    Game();

    /// @brief 用给定种子构造一局默认状态。
    /// @param seed 骰子随机源的种子；同一构建、同一平台上，同一种子的骰序相同
    /// @note 这里只固定骰子；AI 的随机源由 ai::set_random_seed 单独播种，两者必须
    ///       由调用方同时设置，否则“同种子复现”只覆盖一半
    explicit Game(std::uint32_t seed);

    /// @brief 重置为全新对局并记录发起方阵营。
    /// @param player1_side 发起方（CLI/GUI 中即人类）的阵营，必须是红方或蓝方
    /// @throws std::invalid_argument player1_side 不是红方或蓝方
    /// @note player1_side 只表示“哪一方是我方”，不代表先手；先手固定红方，
    ///       由 check_both_ready 在双方布阵完成后设置。
    void prepare_new_game(Side player1_side);

    /// @brief 提交某一方的布阵结果。
    /// @param layout 1~6 的排列，语义见 Board::setup_custom
    /// @throws std::logic_error 未指定发起方、已离开布阵阶段或该方已提交过布阵。
    /// @throws std::invalid_argument side 不是红蓝，或 layout 不是 1~6 的排列
    /// @note 双方都就绪后自动进入 ThrowingDice
    void submit_layout(Side side, const Board::Layout& layout);

    /// @brief 将给定局面作为新起点，保留当前随机流并清空走子记录。
    /// @param game_state 局面快照；拷贝进对局对象，调用方的局面不受影响
    /// @throws std::invalid_argument 状态不满足 core::validate_state 的约束
    /// @note 即使调用方来自 storage，这里也会重新校验，非法局面不会进入对局对象
    void load_game(const GameState& game_state);

    /// @brief 在独立对局中重演记录，按骰序和棋规逐手核对，不重新运行 AI。
    /// @param start 起点自带的骰点已包含在快照内，第一手直接使用。
    /// @param moves 每手只读取骰点和走法，走子与吃子信息从棋盘重建。
    /// @param pending_dice 最后一手之后新掷出、还没用于走子的点数。
    /// @throws std::invalid_argument 起点、骰序、走法或终局边界不合法。
    [[nodiscard]] static Game replay(const GameSnapshot& start,
                                     const std::vector<MoveRecord>& moves = {},
                                     std::optional<int> pending_dice = std::nullopt);

    /// @brief 本段走子记录之前的局面和随机流。
    [[nodiscard]] const GameSnapshot& start() const noexcept;
    /// @brief 从起点至今已成功落子的记录，按发生顺序排列。
    [[nodiscard]] const std::vector<MoveRecord>& history() const noexcept;
    /// @brief 起点之后新掷出、尚未落子的骰点。起点自带的点数不在此重复记录。
    [[nodiscard]] std::optional<int> pending_dice() const noexcept;

    /// @brief 掷骰子并进入对应方的走子阶段。
    /// @throws std::logic_error 不在掷骰阶段、当前方无效或已达次数上限。失败时不消耗骰子。
    /// @note 点数在 1..kDiceFaceCount 均匀分布。掷骰后当前方不变，进入 Thinking。
    void roll_dice();

    /// @brief 走一步棋，并完成判胜、换手、清骰等结算。
    /// @throws std::logic_error 不在思考阶段、没有骰子、当前方无效
    /// @throws std::invalid_argument 走法非法（原因来自 rules::check_move）
    void make_move(Pos from, Pos to);

    /// @brief 借用当前局面。引用随对局更新，若要保留落子前的状态，请复制返回值。
    [[nodiscard]] const GameState& get_state() const;

    /// @brief 本局骰子随机源使用的种子。
    /// @note 存档记录该值，读档端用“同一种子 + 已掷次数”还原骰序
    [[nodiscard]] std::uint32_t seed() const noexcept;

    /// @brief 当前随机流已经掷骰的次数。开新局时清零，恢复随机流时采用存档中的计数。
    /// @note 读档端在还原种子后按该次数重放掷骰，得到与存档时相同的下一掷
    [[nodiscard]] std::uint64_t roll_count() const noexcept;

    /// @brief 本局随机流的快照，可直接写进存档。
    [[nodiscard]] RngState rng_state() const noexcept;

    /// @brief 还原随机流：种子与已掷次数共同决定下一掷。
    /// @param rng 存档里记录的随机流快照
    /// @throws std::invalid_argument rng.rolls 超过 kMaxRollCount
    /// @note 以当前局面和还原后的随机流重新开始记录。AI 随机源由调用方单独播种。
    void restore_rng_state(RngState rng);

private:
    /// @brief 从 gen_ 抽取一个骰点，不修改对局状态。
    /// @note roll_dice 与 restore_rng_state 共用，保证“重放”与“实掷”消耗完全相同的随机序列。
    [[nodiscard]] int draw_dice();

    /// @brief 双方布阵都完成后，进入掷骰阶段并指定红方先手。
    void check_both_ready();

    void reset_history();

    GameSnapshot start_;
    std::vector<MoveRecord> history_;
    GameState game_state_;        ///< 当前对局快照
    std::mt19937 gen_;            ///< 骰子随机源；每局一个实例，避免跨局共享状态
    std::uint32_t seed_{};        ///< gen_ 的初始种子，存档与复现用
    std::uint64_t roll_count_{};  ///< 已掷次数，读档时用于推进到同一骰序位置
};

/// @brief 在 state 的副本上走子并完成结算，返回新状态。
/// @pre `state.phase` 是 `Thinking`，且 `state.current_dice` 有值。
/// @throws std::invalid_argument 阶段、骰子或走法非法
/// @note 公共入口校验走法并完整判胜。与 AI 内部入口共用 settle_after_move，
///       由它根据胜负更新阶段、换手并清骰。
[[nodiscard]] GameState apply_move_and_settle(const GameState& state, Pos from, Pos to);

}  // namespace core
