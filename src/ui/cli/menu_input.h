/// @file src/ui/cli/menu_input.h
/// @brief 解析命令行菜单上从 1 开始的选项编号。

#pragma once

#include <optional>
#include <string_view>

#include "parse/integer.h"

namespace cli {

/// @return 用户输入的编号，范围为 1 到 count。空行或无效输入返回 std::nullopt。
/// @note 访问容器时需将编号减一。
[[nodiscard]] inline std::optional<int> menu_number(std::string_view text, int count) {
    const auto values = parse::integers<1>(text);
    if (!values) {
        return std::nullopt;
    }
    const int number = (*values)[0];
    if (number < 1 || number > count) {
        return std::nullopt;
    }
    return number;
}

}  // namespace cli
