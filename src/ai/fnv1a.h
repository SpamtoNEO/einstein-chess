/// @file src/ai/fnv1a.h
/// @brief 标准 64 位 FNV-1a 哈希，用于 AI 随机播种、搜索局面索引与权重校验。
///
/// FNV-1a 逐字节处理输入：先与当前字节异或，再乘质数。调用方必须提供稳定的
/// 字节序列；不要把带填充的结构体直接传给 update()。

#pragma once

#include <cstddef>
#include <cstdint>

namespace ai::detail {

/// @brief FNV-1a 64 位偏移基。
inline constexpr std::uint64_t kFnv1aOffsetBasis = 14695981039346656037ULL;

/// @brief FNV-1a 64 位质数。
inline constexpr std::uint64_t kFnv1aPrime = 1099511628211ULL;

/// @brief 标准 FNV-1a 64 位累加器。
class Fnv1a64 {
public:
    /// @brief 处理一个字节。
    /// @param byte 输入字节
    void update(std::uint8_t byte) noexcept {
        hash_ ^= byte;
        hash_ *= kFnv1aPrime;
    }

    /// @brief 按内存顺序处理一段字节。
    /// @param data 字节起始地址；size 为 0 时可为 nullptr
    /// @param size 字节数
    void update(const void* data, std::size_t size) noexcept {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        for (std::size_t i = 0; i < size; ++i) {
            update(bytes[i]);
        }
    }

    /// @brief 当前哈希值。
    /// @return 64 位 FNV-1a 结果
    [[nodiscard]] std::uint64_t value() const noexcept {
        return hash_;
    }

private:
    std::uint64_t hash_{kFnv1aOffsetBasis};
};

/// @brief 计算一段字节的标准 FNV-1a 64 位哈希。
/// @param data 字节起始地址；size 为 0 时可为 nullptr
/// @param size 字节数
/// @return 64 位 FNV-1a 结果
[[nodiscard]] inline std::uint64_t fnv1a64(const void* data, std::size_t size) noexcept {
    Fnv1a64 hasher;
    hasher.update(data, size);
    return hasher.value();
}

}  // namespace ai::detail
