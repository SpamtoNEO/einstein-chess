/// @file src/ai/endgame.h
/// @brief 四子残局表。每项保存行棋方尚未掷骰时，双方都走最优着法的胜率。

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "core/game_state.h"

namespace ai::detail::endgame {

inline constexpr int kPieceLimit = 4;
// 编号、格子和对称变换按爱因斯坦棋的固定棋盘编码。
static_assert(core::Board::kSize == 5 && core::Board::kPiecesPerSide == 6);

// 生成器和加载器都核对同一份完整文件的 FNV-1a，防止把其他布局的下标当作本表使用。
inline constexpr std::uint64_t kChecksum = 0x4230d8733665f5dcULL;

/// @brief 一方最多三子。按朝右下角行棋的方向，依格子序号递增编码。
struct TeamKey {
    static constexpr int kSquareBase = core::Board::kCellCount;
    static constexpr int kLabelBase = 8;  // 每个编号占三位

    static constexpr int capacity(int base) {
        return base * base * base;  // 三位编码已包含单子和双子
    }

    int squares = 0;
    int labels = 0;
    int count = 0;

    void append(int square, int id) {
        // 非终局不占己方终点，格子编码 1～24。编号 1～6 用三位保存。
        squares = squares * kSquareBase + square + 1;
        labels = labels * kLabelBase + id;
        ++count;
    }
};

/// @brief 同一方的所有布置按子数分组。对阵两方各存一个下标就能定位到双方局面。
struct TeamIndex {
    std::uint32_t transpose = 0;
    std::uint32_t local = 0;
    std::array<std::uint32_t, kPieceLimit> start{};  ///< 按对手子数选择起始位置
};
static_assert(sizeof(TeamIndex) == 6 * sizeof(std::uint32_t));

struct Table {
    std::array<std::uint32_t, TeamKey::capacity(TeamKey::kSquareBase)> squares{};
    std::array<std::uint32_t, TeamKey::capacity(TeamKey::kLabelBase)> labels{};
    std::vector<TeamIndex> teams;
    std::vector<std::uint64_t> occupied;
    std::vector<std::uint32_t> prefix;
    std::vector<std::uint32_t> entries;
    std::vector<double> probabilities;

    [[nodiscard]] std::uint32_t team(const TeamKey& key) const {
        return squares[key.squares] + labels[key.labels];
    }

    // 同时沿主对角线翻转双方，仍是同一个问题。两种下标中只保留较小的那个。
    [[nodiscard]] std::uint32_t slot(std::uint32_t mover, std::uint32_t other,
                                     int other_count) const {
        const auto& a = teams[mover];
        const auto& b = teams[other];
        return std::min(a.start[other_count] + b.local,
                        teams[a.transpose].start[other_count] + teams[b.transpose].local);
    }

    /// @brief 按指定一方返回胜率。调用方须先保证棋盘布局合法。
    /// @throws std::invalid_argument 阵营无效、局面不在掷骰前或超出四子表范围。
    /// @throws std::logic_error 表中缺少预期的局面。
    [[nodiscard]] double win_rate(const core::GameState& state, core::Side perspective) const;
};

/// @brief 读取并校验指定的四子表。
/// @throws std::runtime_error 无法读取、文件截断或内容不符。
[[nodiscard]] Table load(const std::filesystem::path& path);

/// @brief 首次调用时从 data 目录加载，进程内共享只读实例。
/// @throws std::runtime_error 无法定位、读取或校验四子表。
[[nodiscard]] const Table& table();

/// @brief 根节点只数一次棋子，在搜索中随落子更新。默认构造表示不查表。
class Probe {
public:
    Probe() = default;
    explicit Probe(const core::Board& board) {
        const auto [red, blue] = board.count_both_pieces();
        remaining_ = red + blue;
    }

    /// @brief 从落子前的棋盘推算剩余子数，原计数不变。
    [[nodiscard]] Probe after(const core::Board& board, const core::Move& move) const {
        Probe next = *this;
        // 目标格被占用就少一子，吃己方也一样。
        if (remaining_ && board.at(move.to).side != core::Side::None) {
            --next.remaining_;
        }
        return next;
    }

    [[nodiscard]] bool enabled() const {
        return remaining_ > 0;
    }

    [[nodiscard]] bool covered() const {
        return enabled() && remaining_ <= kPieceLimit;
    }

private:
    int remaining_ = 0;
};

/// @pre 局面在四子表范围内，且处于合法的 Thinking 阶段。
/// @return 唯一走法、直接胜着或查表选出的最高胜率走法。
/// @throws std::invalid_argument 没有合法走法。
/// @throws std::runtime_error 需要查表时加载失败。
[[nodiscard]] core::Move choose_move(const core::GameState& state);

}  // namespace ai::detail::endgame
