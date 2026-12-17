/// @file src/ai/transposition.cpp
/// @brief Expectiminimax 机会节点置换表的实现。

#include "transposition.h"

#include <algorithm>
#include <stdexcept>

#include "fnv1a.h"

namespace ai::detail {

TranspositionTable::Key::Key(const PiecePositions& positions, core::Side mover, int remaining)
    : squares(positions.squares()), side(mover), depth(remaining) {
    Fnv1a64 hasher;
    hasher.update(squares.data(), squares.size());
    hasher.update(static_cast<std::uint8_t>(side));
    for (int shift = 0; shift < 32; shift += 8) {
        hasher.update(static_cast<std::uint8_t>(static_cast<std::uint32_t>(depth) >> shift));
    }
    // 桶号只取低位，先把高位也混进来。
    hash = static_cast<std::size_t>(hasher.value() ^ (hasher.value() >> 32));
}

TranspositionTable::TranspositionTable(std::size_t bucket_count) {
    if (bucket_count == 0 || (bucket_count & (bucket_count - 1)) != 0) {
        throw std::invalid_argument("置换表桶数必须是 2 的幂");
    }
    buckets_.resize(bucket_count);
}

void TranspositionTable::advance() noexcept {
    hits_ = 0;
    full_skips_ = 0;
    if (++age_ == 0) {
        // 回合计数绕回时，旧编号即将重新生效，必须真正清空一次。
        std::fill(buckets_.begin(), buckets_.end(), Bucket{});
        age_ = first_age_ = 1;
        size_ = 0;
    }
}

void TranspositionTable::clear() noexcept {
    advance();
    first_age_ = age_;
    root_ = core::Side::None;
    size_ = 0;
}

void TranspositionTable::begin_turn(core::Side root, bool use_endgame_table) noexcept {
    if (root != root_ || use_endgame_table != use_endgame_table_) {
        clear();
        root_ = root;
        use_endgame_table_ = use_endgame_table;
    } else {
        advance();
    }
}

bool TranspositionTable::lookup(const Key& key, SearchValue& value) noexcept {
    if (key.depth <= 0) {
        return false;
    }
    auto& bucket = buckets_[key.hash & (buckets_.size() - 1)];
    for (auto& entry : bucket.items) {
        if (entry.age >= first_age_ && entry.matches(key)) {
            ++hits_;
            entry.age = age_;
            value = {entry.score, entry.solved};
            return true;
        }
    }
    return false;
}

TranspositionTable::Entry& TranspositionTable::replacement(Bucket& bucket,
                                                           const Key& key) noexcept {
    auto& a = bucket.items[0];
    auto& b = bucket.items[1];
    // 逻辑清表后空位按固定顺序使用，避免上一局影响同深度时的替换顺序。
    if (a.age < first_age_ || a.matches(key)) {
        return a;
    }
    if (b.age < first_age_ || b.matches(key)) {
        return b;
    }
    if (a.age != b.age) {
        return a.age < b.age ? a : b;
    }
    return a.depth <= b.depth ? a : b;
}

void TranspositionTable::store(const Key& key, SearchValue value) noexcept {
    if (key.depth <= 0) {
        return;
    }
    auto& bucket = buckets_[key.hash & (buckets_.size() - 1)];
    auto& entry = replacement(bucket, key);
    if (entry.age == age_ && entry.depth > key.depth) {
        ++full_skips_;
        return;
    }
    if (entry.age < first_age_) {
        ++size_;
    }
    entry = {key.squares, key.side, value.solved, key.depth, age_, value.score};
}

}  // namespace ai::detail
