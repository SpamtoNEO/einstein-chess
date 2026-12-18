/// @file src/ui/cli/save_menu.h
/// @brief 命令行的存档选择、管理和历史展示。

#pragma once

#include <optional>
#include <string>

#include "storage/save_manager.h"

namespace cli {

/// @brief 在存档列表里按序号操作。返回选中的名称，取消、空库或输入结束时返回空值。
[[nodiscard]] std::optional<std::string> choose_save(storage::SaveManager& manager);

/// @brief 续玩前确认存档里指定的权重路径。留空使用默认权重的对局无需确认。
/// @return 同意使用或已换成新路径时返回 true，取消或输入结束时返回 false。
/// @throws std::filesystem::filesystem_error 无法把新路径转为绝对路径。
[[nodiscard]] bool confirm_weights(ai::PlayerConfig& opponent);

/// @brief 读档时显示已有走子，现场快照没有记录时跳过。
void print_history(const core::Game& game);

}  // namespace cli
