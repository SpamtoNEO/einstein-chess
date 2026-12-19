/// @file src/ui/save_text.h
/// @brief CLI 和 GUI 共用的存档名称显示规则。

#pragma once

#include <string>
#include <string_view>

namespace ui {

/// @brief 标出不可见的 U+FEFF。只用于展示，编辑框仍填入原名。
[[nodiscard]] inline std::string save_text(std::string_view name) {
    constexpr std::string_view kBom = u8"\uFEFF";
    std::string text;
    while (!name.empty()) {
        const auto pos = name.find(kBom);
        text += name.substr(0, pos);
        if (pos == std::string_view::npos) {
            break;
        }
        text += "⟨U+FEFF⟩";
        name.remove_prefix(pos + kBom.size());
    }
    return text;
}

}  // namespace ui
