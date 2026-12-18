/// @file src/storage/save_name.cpp
/// @brief 命令行、图形界面和存档库共用的 UTF-8 存档名规则。

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

#include "save_manager.h"

namespace storage {
namespace {

constexpr std::size_t kMaxNameBytes = 64;

// 逐字符检查，避免把损坏的字节显示成替换符后再用显示文本寻找存档。
char32_t next_character(std::string_view text, std::size_t& pos) {
    const auto first = static_cast<unsigned char>(text[pos++]);
    if (first < 0x80) {
        return first;
    }
    if (first < 0xc2 || first > 0xf4) {
        throw std::invalid_argument("存档名不是有效的 UTF-8");
    }

    const int extra = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
    char32_t value = first & (0x3fU >> extra);
    for (int i = 0; i < extra; ++i) {
        if (pos == text.size() || (text[pos] & 0xc0) != 0x80) {
            throw std::invalid_argument("存档名不是有效的 UTF-8");
        }
        value = (value << 6) | (text[pos++] & 0x3fU);
    }
    if ((extra == 2 && value < 0x800) || (extra == 3 && value < 0x10000) ||
        (value >= 0xd800 && value <= 0xdfff) || value > 0x10ffff) {
        throw std::invalid_argument("存档名不是有效的 UTF-8");
    }
    return value;
}

bool is_space(char32_t ch) {
    return ch == U' ' || ch == 0xa0 || ch == 0x1680 || (ch >= 0x2000 && ch <= 0x200a) ||
           ch == 0x202f || ch == 0x205f || ch == 0x3000;
}

}  // namespace

std::string normalize_save_name(std::string_view input) {
    std::size_t begin = input.size();
    std::size_t end = 0;
    for (std::size_t pos = 0; pos < input.size();) {
        const auto start = pos;
        const auto ch = next_character(input, pos);
        if (ch < 0x20 || (ch >= 0x7f && ch <= 0x9f) || ch == 0x2028 || ch == 0x2029) {
            throw std::invalid_argument("存档名不能包含控制字符或换行");
        }
        if (!is_space(ch)) {
            if (begin == input.size()) {
                begin = start;
            }
            end = pos;
        }
    }
    if (end == 0) {
        throw std::invalid_argument("存档名不能为空");
    }
    if (end - begin > kMaxNameBytes) {
        throw std::invalid_argument("存档名过长，最多 " + std::to_string(kMaxNameBytes) + " 字节");
    }
    return std::string(input.substr(begin, end - begin));
}

}  // namespace storage
