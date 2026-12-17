/// @file src/ai/transposition.h
/// @brief Expectiminimax 机会节点的置换表。

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "piece_positions.h"

namespace ai::detail {

/// @brief 一棵子树在给定深度的评分。即使估值恰好是 0 或 1，也不能据此判断已算到底。
struct SearchValue {
    double score = 0.0;
    bool solved = false;  ///< 所有分支均已到终局或查到残局表，没有使用静态评估
};

/// @brief 缓存已完整搜索的掷骰节点。同一局内可以复用同一视角、同一评估方式的结果。
class TranspositionTable {
public:
    /// @brief 查找和写入共用一次哈希。掷骰前的局面只需棋子位置、行棋方和剩余深度。
    struct Key {
        Key(const PiecePositions& positions, core::Side mover, int remaining);

        PiecePositions::Squares squares;
        core::Side side;
        int depth;
        std::size_t hash;
    };

    /// @param bucket_count 桶数必须是 2 的幂，每桶两项，默认共 32 MiB。
    explicit TranspositionTable(std::size_t bucket_count = 1U << 19U);

    /// @brief 同一局的下一次竞速评估搜索。换视角或切换四子表时丢弃之前的结果。
    void begin_turn(core::Side root, bool use_endgame_table) noexcept;

    /// @brief 使全部旧记录失效，保留已分配的空间。
    void clear() noexcept;

    /// @brief 命中时写入值并刷新最近使用的回合。只查剩余深度为正的局面。
    [[nodiscard]] bool lookup(const Key& key, SearchValue& value) noexcept;

    /// @brief 保存完整结果。优先替换最久未使用的记录，同一回合优先保留深层结果。
    void store(const Key& key, SearchValue value) noexcept;

    [[nodiscard]] std::size_t size() const noexcept {
        return size_;
    }

    [[nodiscard]] std::size_t hits() const noexcept {
        return hits_;
    }

    /// @brief 本次搜索中因桶内两项都更深且刚用过而放弃写入的次数。
    [[nodiscard]] std::size_t full_skips() const noexcept {
        return full_skips_;
    }

private:
    struct Entry {
        PiecePositions::Squares squares{};
        core::Side side{};
        bool solved{};
        int depth{};
        std::uint32_t age{};  ///< 最近一次写入或命中的回合，0 表示空位
        double score{};

        [[nodiscard]] bool matches(const Key& key) const noexcept {
            return depth == key.depth && side == key.side && squares == key.squares;
        }
    };

    struct alignas(64) Bucket {
        Entry items[2];
    };
    static_assert(sizeof(Bucket) == 64);

    void advance() noexcept;
    [[nodiscard]] Entry& replacement(Bucket& bucket, const Key& key) noexcept;

    std::vector<Bucket> buckets_;
    std::uint32_t age_ = 1;
    std::uint32_t first_age_ = 1;  ///< 本局首个有效回合，清表时只移动这条界线
    core::Side root_ = core::Side::None;
    bool use_endgame_table_ = false;
    std::size_t size_ = 0;
    std::size_t hits_ = 0;
    std::size_t full_skips_ = 0;
};

}  // namespace ai::detail
