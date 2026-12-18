/// @file src/parse/integer.h
/// @brief 严格解析整数。各接口均要求完整消费输入，拒绝溢出。

#pragma once

#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <system_error>

namespace parse {

/// @brief 解析十进制无符号整数，允许前导零。
/// @return 输入为空、含非数字字符或超出 std::uint32_t 范围时返回空值。
[[nodiscard]] inline std::optional<std::uint32_t> uint32(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    if (text.front() == '-' || text.front() == '+') {
        return std::nullopt;
    }

    std::uint32_t value = 0;
    const char* const first = text.data();
    const char* const last = first + text.size();
    const auto result = std::from_chars(first, last, value);

    // ec 非零表示非法字符或溢出；ptr 未到末尾表示还有多余字符。
    if (result.ec != std::errc{} || result.ptr != last) {
        return std::nullopt;
    }
    return value;
}

/// @brief 解析恰好 N 个以空白分隔的整数，允许负数和首尾空白。
/// @return 数量不符、格式错误或整数溢出时返回空值。
template <std::size_t N>
[[nodiscard]] std::optional<std::array<int, N>> integers(std::string_view text) {
    std::array<int, N> values{};
    std::size_t pos = 0;
    for (int& value : values) {
        while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) {
            ++pos;
        }
        if (pos >= text.size()) {
            return std::nullopt;
        }

        const char* const first = text.data() + pos;
        const char* const last = text.data() + text.size();
        const auto result = std::from_chars(first, last, value);
        if (result.ec != std::errc{} ||
            (result.ptr != last && !std::isspace(static_cast<unsigned char>(*result.ptr)))) {
            return std::nullopt;
        }
        pos = static_cast<std::size_t>(result.ptr - text.data());
    }

    while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) {
        ++pos;
    }
    if (pos != text.size()) {
        return std::nullopt;
    }
    return values;
}

/// @brief 解析恰好 N 个用指定分隔符连接的整数，如 `1-2-3-4-5-6`。
/// @return 空段、多余空白、数量不符或整数无效时返回空值。
/// @note 用负号分隔时只能表示非负整数。
template <std::size_t N>
[[nodiscard]] std::optional<std::array<int, N>> separated_integers(std::string_view text,
                                                                   char separator) {
    static_assert(N > 0, "至少需要一个整数");
    std::array<int, N> values{};
    std::size_t pos = 0;
    for (std::size_t index = 0; index < N; ++index) {
        const std::size_t end = text.find(separator, pos);
        const std::size_t stop = (end == std::string_view::npos) ? text.size() : end;
        if (stop == pos) {
            return std::nullopt;
        }

        const char* const first = text.data() + pos;
        const char* const last = text.data() + stop;
        const auto result = std::from_chars(first, last, values[index]);
        if (result.ec != std::errc{} || result.ptr != last) {
            return std::nullopt;
        }
        pos = (end == std::string_view::npos) ? text.size() : end + 1;

        if (index + 1 == N && end != std::string_view::npos) {
            return std::nullopt;
        }
        if (index + 1 < N && end == std::string_view::npos) {
            return std::nullopt;
        }
    }
    return values;
}

}  // namespace parse
