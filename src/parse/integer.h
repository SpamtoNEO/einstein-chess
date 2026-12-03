/// @file src/parse/integer.h
/// @brief 严格文本解析：把命令行与交互输入的一行文本转换为整数。
///
/// 只做"外部文本 → 程序内的值"这一个方向，不负责格式化、拼接或编码转换；
/// 反方向的需求请放到各自的输出代码里。刻意不依赖 Qt、SQLite 或游戏核心，
/// 因此可以被交互式命令行、基准工具与普通单元测试共同使用。
///
/// 所有函数都要求整段文本被恰好消费：多余字符、正负号、溢出都按失败处理，
/// 不用 `strtol`/`stoul`，避免负号回绕、`errno` 的平台差异与宽度截断。

#pragma once

#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <optional>
#include <string_view>
#include <system_error>

namespace parse {

/// @brief 解析一个 32 位无符号整数。
/// @param text 待解析的整行文本
/// @return 解析成功返回数值；空串、带正负号、含空白或尾随字符、超出
///         `unsigned int` 范围时返回 `std::nullopt`
/// @note 种子、编号这类"非负且有上界"的量用它；不接受 `0x` 前缀，
///       写入端也只输出十进制，保证同一种子只有一种写法。
[[nodiscard]] inline std::optional<unsigned int> uint32(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    if (text.front() == '-' || text.front() == '+') {
        return std::nullopt;
    }

    unsigned int value = 0;
    const char* const first = text.data();
    const char* const last = first + text.size();
    const auto result = std::from_chars(first, last, value);

    // ec 非零表示非法字符或溢出；ptr 未到末尾表示还有多余字符。
    if (result.ec != std::errc{} || result.ptr != last) {
        return std::nullopt;
    }
    return value;
}

/// @brief 严格解析恰好 N 个整数。
/// @param text 待解析的整行文本
/// @return 恰好读满 N 个整数且其后只剩空白时返回数组，否则返回 `std::nullopt`
/// @note 多一个 token（例如走法写成 5 个数）直接返回 `std::nullopt`，不像
///       `operator>>` 循环那样静默忽略；负数可以解析，范围由调用方决定。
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
        if (result.ec != std::errc{} || result.ptr == first) {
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

/// @brief 严格解析恰好 N 个用固定分隔符连写的整数，如 `1-2-3-4-5-6`。
/// @param text 待解析的整段文本
/// @param separator 分隔符；两侧都不允许出现空白或空段
/// @return 恰好读满 N 个整数时返回数组，否则返回 `std::nullopt`
/// @note 与 `integers` 分开是因为分隔符与符号冲突：`1-2-3` 若按"空格+符号"解析会变成
///       `1`、`-2`、`-3`。本函数按分隔符切段、每段独立解析；分隔符同时充当符号时无法
///       区分，因此它只适合非负整数（布阵文本 `1-2-3-4-5-6` 正是这种）。
template <std::size_t N>
[[nodiscard]] std::optional<std::array<int, N>> separated_integers(std::string_view text,
                                                                   char separator) {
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
