/// @file src/ui/cli/save_menu.h
/// @brief 命令行的存档选择、管理和历史展示。

#pragma once

#include <cstdint>
#include <optional>

#include "storage/save_manager.h"

namespace cli {

/// @brief 按列表序号读档、改名或删除。选中时返回存档 ID。
/// @return 取消、空库、输入结束或读取列表失败时返回空值。操作失败会在终端提示。
[[nodiscard]] std::optional<std::int64_t> choose_save(storage::SaveManager& manager);

/// @brief 续玩前确认存档里指定的权重路径。留空使用默认权重的对局无需确认。
/// @return 同意使用或更换路径时返回 true，更换的绝对路径写回 opponent。取消或输入结束返回 false。
/// @throws std::filesystem::filesystem_error 无法把新路径转为绝对路径。
[[nodiscard]] bool confirm_weights(ai::PlayerConfig& opponent);

/// @brief 读档时显示已有走子，现场快照没有记录时跳过。
void print_history(const core::Game& game);

}  // namespace cli
