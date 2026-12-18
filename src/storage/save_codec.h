/// @file src/storage/save_codec.h
/// @brief 存档中起始局面与对手配置两个文本字段的编解码。

#pragma once

#include <string>

#include "ai/config.h"
#include "core/game_state.h"

namespace storage::detail {

/// @brief 记录起点的局面字段和棋盘，骰子随机流另存为整数列。
[[nodiscard]] std::string encode_start(const core::GameState& state);
/// @brief 核对字段格式和取值，局面合法性由 Game 重演前检查。
[[nodiscard]] core::GameState decode_start(const std::string& data);
/// @brief 仅记录本局生效的算法参数。
[[nodiscard]] std::string encode_opponent(const ai::PlayerConfig& config);
/// @brief 读取并检查对手参数，不提前加载外部文件。
[[nodiscard]] ai::PlayerConfig decode_opponent(const std::string& data);

}  // namespace storage::detail
