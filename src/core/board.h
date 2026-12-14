/// @file src/core/board.h
/// @brief 5x5 棋盘的存放与查询。
///
/// 只负责数据，不做任何走法判定；规则全部在 core::rules 中。

#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>

#include "types.h"

namespace core {

/// @brief 5x5 棋盘：按 [x][y] 存放棋子，行列下标即 Pos.x / Pos.y，不做转置。
class Board {
public:
    static constexpr int kPiecesPerSide{6};                  ///< 每方棋子数
    static constexpr std::size_t kSize{5};                   ///< 棋盘边长（5x5）
    static constexpr std::size_t kCellCount{kSize * kSize};  ///< 棋盘格数（25）

    /// @brief 一方的布阵，下标对应初始区的格子，值为棋子编号。
    using Layout = std::array<int, kPiecesPerSide>;

    /// @brief 红方初始区坐标，按布阵落位顺序排列：layout[i] 落在第 i 个格子。
    inline static constexpr std::array<Pos, kPiecesPerSide> kRedStartPositions{
        {{0, 0}, {0, 1}, {0, 2}, {1, 0}, {1, 1}, {2, 0}}};
    /// @brief 蓝方初始区坐标，与红方关于棋盘中心对称，顺序同红方。
    inline static constexpr std::array<Pos, kPiecesPerSide> kBlueStartPositions{
        {{4, 4}, {4, 3}, {4, 2}, {3, 4}, {3, 3}, {2, 4}}};

    /// @brief 构造空棋盘：25 格全部为 {Side::None, 0}。
    Board();

    /// @brief 坐标是否落在棋盘内。纯边界判断，不抛异常。
    [[nodiscard]] bool is_in_bounds(const Pos& p) const noexcept;

    /// @brief 读取指定格子（只读）。
    /// @throws std::out_of_range 坐标越界
    [[nodiscard]] const Piece& at(const Pos& p) const;

    /// @brief 读取指定格子（可写）。
    /// @throws std::out_of_range 坐标越界
    [[nodiscard]] Piece& at(const Pos& p);

    /// @brief 指定阵营的某个编号棋子是否还在场上。
    /// @note 全盘扫描 25 格；空格编号为 0，因此 id=0 只在 side 为 None 时可能匹配。
    [[nodiscard]] bool has_piece(Side side, int id) const;

    /// @brief 定位指定阵营、指定编号棋子的坐标。
    /// @return 找到返回坐标，不在场上返回 std::nullopt
    [[nodiscard]] std::optional<Pos> find_piece(Side side, int id) const;

    /// @brief 统计某方剩余棋子数。允许吃己方棋子，所以结果可能小于 kPiecesPerSide。
    [[nodiscard]] int count_pieces(Side side) const;

    /// @brief 一次扫盘同时统计双方剩余棋子数。
    /// @return {红方子数, 蓝方子数}
    [[nodiscard]] std::pair<int, int> count_both_pieces() const;

    /// @brief 某方的初始区坐标表（按布阵落位顺序排列）。
    /// @param side 必须是红方或蓝方
    /// @throws std::invalid_argument side 为 Side::None
    [[nodiscard]] static const std::array<Pos, kPiecesPerSide>& start_positions(Side side);

    /// @brief 查询某格在该方初始区中的落位序号。
    /// @param side 阵营；Side::None 一律返回空
    /// @param pos 棋盘坐标
    /// @return 属于该方初始区时返回 0~kPiecesPerSide-1，否则返回 std::nullopt
    [[nodiscard]] static std::optional<int> start_index(Side side, Pos pos) noexcept;

    /// @brief 布阵必须恰好包含每个合法编号一次。
    [[nodiscard]] static bool is_valid_layout(const Layout& layout) noexcept;

    /// @brief 用给定排列在初始区布阵（布阵阶段调用）。
    ///
    /// layout[i] 依次落在 start_positions(side) 的第 i 个格子。
    /// 写入前先清空该方全部棋子，因此重复调用是“替换”而不是“叠加”。
    /// @param side 必须是 Side::Red 或 Side::Blue
    /// @param layout 必须是 1~6 的一个排列（不可缺号、不可重复）
    /// @throws std::invalid_argument side 非法，或 layout 不是合法排列
    /// @note 非法 layout 在清空之前就被拒绝，原棋盘保持不变。
    void setup_custom(Side side, const Layout& layout);

    /// @brief 生成供 CLI 文本界面打印的棋盘快照。
    /// @return 首行列号、每行行号 + 格子内容；空格为 " . "，棋子为 " R1" / " B3"
    [[nodiscard]] std::string to_string() const;

private:
    /// 按 [x][y] 存放，x 为行、y 为列；空格用 {Side::None, 0} 表示。
    std::array<std::array<Piece, kSize>, kSize> cells_{};
};

}  // namespace core
