/// @file src/ai/transposition.cpp
/// @brief Expectiminimax 机会节点置换表的实现。

#include "transposition.h"

#include <cstddef>
#include <cstdint>

namespace ai::detail {
namespace {

constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

void hash_byte(std::uint64_t& hash, std::uint8_t value) noexcept {
    hash ^= value;
    hash *= kFnvPrime;
}

}  // namespace

TranspositionTable::TranspositionTable(std::size_t max_entries) : max_entries_(max_entries) {
    entries_.reserve(std::min<std::size_t>(max_entries_, 1U << 16U));
}

bool TranspositionTable::lookup(const core::GameState& state, int depth, double& value) const {
    if (depth <= 0) {
        return false;
    }
    const Key key = make_key(state, depth);
    const auto it = entries_.find(key);
    if (it == entries_.end()) {
        ++misses_;
        return false;
    }
    ++hits_;
    value = it->second;
    return true;
}

void TranspositionTable::store(const core::GameState& state, int depth, double value) {
    if (depth <= 0 || max_entries_ == 0) {
        return;
    }
    const Key key = make_key(state, depth);
    if (entries_.size() >= max_entries_ && entries_.find(key) == entries_.end()) {
        // 表满后静默停写：单独计数，调用方可以据此判断上限是否需要调整。
        ++full_skips_;
        return;
    }
    entries_[key] = value;
}

void TranspositionTable::clear() noexcept {
    entries_.clear();
}

std::size_t TranspositionTable::size() const noexcept {
    return entries_.size();
}

std::size_t TranspositionTable::hits() const noexcept {
    return hits_;
}

std::size_t TranspositionTable::misses() const noexcept {
    return misses_;
}

std::size_t TranspositionTable::full_skips() const noexcept {
    return full_skips_;
}

TranspositionTable::Key TranspositionTable::make_key(const core::GameState& state, int depth) {
    Key key{};
    std::size_t index = 0;
    for (std::size_t y = 0; y < core::Board::kSize; ++y) {
        for (std::size_t x = 0; x < core::Board::kSize; ++x) {
            const core::Piece piece = state.board.at({x, y});
            std::uint8_t code = 0;
            if (piece.side == core::Side::Red) {
                code = static_cast<std::uint8_t>(piece.id);
            } else if (piece.side == core::Side::Blue) {
                code = static_cast<std::uint8_t>(piece.id + core::Board::kPiecesPerSide);
            }
            key.cells[index++] = code;
        }
    }
    key.side = static_cast<std::uint8_t>(state.current_side);
    key.depth = static_cast<std::uint32_t>(depth);
    return key;
}

std::size_t TranspositionTable::KeyHash::operator()(const Key& key) const noexcept {
    std::uint64_t hash = kFnvOffset;
    for (const std::uint8_t cell : key.cells) {
        hash_byte(hash, cell);
    }
    hash_byte(hash, key.side);
    for (int shift = 0; shift < 32; shift += 8) {
        hash_byte(hash, static_cast<std::uint8_t>((key.depth >> shift) & 0xFFU));
    }
    return static_cast<std::size_t>(hash);
}

bool TranspositionTable::KeyEqual::operator()(const Key& a, const Key& b) const noexcept {
    return a.side == b.side && a.depth == b.depth && a.cells == b.cells;
}

}  // namespace ai::detail
