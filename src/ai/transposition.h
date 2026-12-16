/// @file src/ai/transposition.h
/// @brief Expectiminimax 机会节点的置换表。

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>

#include "core/game_state.h"

namespace ai::detail {

/// @brief 一棵子树在给定深度的评分。即使估值恰好是 0 或 1，也不能据此判断已算到底。
struct SearchValue {
    double score = 0.0;
    bool solved = false;  ///< 所有分支均已到终局或查到残局表，没有使用静态评估
};

/// @brief 缓存已完整搜索的机会节点（掷骰前），保留是否算到底的信息。
/// @note 每个对象只在一次 `decide_move` 内使用，不跨手复用；键包含剩余深度。
class TranspositionTable {
public:
    /// @param max_entries 最多保存的表项数；达到上限后停止插入
    explicit TranspositionTable(std::size_t max_entries = 1'000'000);

    /// @brief 查找一个机会节点在指定深度的搜索结果。
    /// @param state 掷骰前的局面（`current_dice` 不参与键）
    /// @param depth 剩余搜索层数；小于 1 时不查表
    /// @param value 命中时写入值
    /// @return 命中返回 true
    [[nodiscard]] bool lookup(const core::GameState& state, int depth, SearchValue& value) const;

    /// @brief 保存一个机会节点在指定深度的搜索结果。
    /// @param state 掷骰前的局面
    /// @param depth 剩余搜索层数；小于 1 时不保存
    /// @param value 根方视角的值
    void store(const core::GameState& state, int depth, SearchValue value);

    /// @brief 清空所有表项。
    void clear() noexcept;

    /// @brief 当前表项数。
    [[nodiscard]] std::size_t size() const noexcept;

    /// @brief 累计命中次数，供测试和诊断使用。
    [[nodiscard]] std::size_t hits() const noexcept;

    /// @brief 累计未命中次数，供测试和诊断使用。
    [[nodiscard]] std::size_t misses() const noexcept;

    /// @brief 因表满而放弃写入的次数；非零表示当前上限正在限制表的效果。
    [[nodiscard]] std::size_t full_skips() const noexcept;

private:
    struct Key {
        std::array<std::uint8_t, core::Board::kCellCount> cells{};
        std::uint8_t side = 0;
        /// 不同剩余深度的估值不能混用，保留完整深度。
        std::uint32_t depth = 0;
    };

    struct KeyHash {
        std::size_t operator()(const Key& key) const noexcept;
    };

    struct KeyEqual {
        bool operator()(const Key& a, const Key& b) const noexcept;
    };

    [[nodiscard]] static Key make_key(const core::GameState& state, int depth);

    std::unordered_map<Key, SearchValue, KeyHash, KeyEqual> entries_;
    std::size_t max_entries_ = 0;
    mutable std::size_t hits_ = 0;
    mutable std::size_t misses_ = 0;
    mutable std::size_t full_skips_ = 0;
};

}  // namespace ai::detail
