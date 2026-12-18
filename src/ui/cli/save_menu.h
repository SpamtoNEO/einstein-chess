/// @file src/ui/cli/save_menu.h
/// @brief 命令行的存档选择、管理和历史展示。

#pragma once

#include <optional>
#include <string>

#include "storage/save_manager.h"

namespace cli {

/// @brief 在存档列表里按序号操作。返回选中的名称，取消、空库或输入结束时返回空值。
[[nodiscard]] std::optional<std::string> choose_save(storage::SaveManager& manager);

/// @brief 读档时显示已有走子，现场快照没有记录时跳过。
void print_history(const core::Game& game);

}  // namespace cli
