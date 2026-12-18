/// @file benchmarks/match_text.h
/// @brief 配对赛的布阵、起点和 CSV 使用相同的 UTF-8 文本约定。

#pragma once

#include <cstddef>
#include <istream>
#include <string>
#include <string_view>

namespace benchmark {

/// @brief 读取一行，跳过文件开头的 UTF-8 BOM 和 Windows 换行中的回车。
/// @param line_number 从零开始，每次尝试前进一行，文件截断时也能指出缺少哪一行。
[[nodiscard]] inline bool read_match_line(std::istream& input, std::string& line,
                                          std::size_t& line_number) {
    ++line_number;
    if (!std::getline(input, line)) {
        return false;
    }
    constexpr std::string_view kBom = "\xEF\xBB\xBF";
    if (line_number == 1 && line.compare(0, kBom.size(), kBom) == 0) {
        line.erase(0, kBom.size());
    }
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    return true;
}

}  // namespace benchmark
