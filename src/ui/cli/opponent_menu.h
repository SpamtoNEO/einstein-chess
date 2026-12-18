/// @file src/ui/cli/opponent_menu.h
/// @brief 选择预设或逐项设置本局的电脑对手。

#pragma once

#include <optional>

#include "ai/config.h"

namespace cli {

/// @brief 选定可用的对手。自定义途中输入 back 回到预设列表，输入结束时返回空值。
[[nodiscard]] std::optional<ai::PlayerConfig> choose_opponent();

}  // namespace cli
