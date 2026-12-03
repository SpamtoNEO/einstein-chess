/// @file src/ui/cli/menu_input.h
/// @brief 交互式命令行菜单的编号解析：把一行文本解释成 1..count 的序号。
///
/// 编号语义属于界面层（用户看到的是从 1 开始的菜单项），所以它不放进
/// `parse` 模块；底层"整行文本 → 整数"的严格规则由 `parse::integers`
/// 提供，两边共用同一套边界处理。

#pragma once

#include <optional>
#include <string_view>

#include "parse/integer.h"

namespace cli {

/// @brief 解析菜单里以 1 开始的编号。
/// @param text 待解析的整行文本
/// @param count 菜单项总数，由调用方按当前菜单传入
/// @return 落在 1..count 内返回编号，否则返回 `std::nullopt`；空行由调用方处理
/// @note 返回的是用户看到的编号而不是下标，调用方按 `编号 - 1` 取下标。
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
