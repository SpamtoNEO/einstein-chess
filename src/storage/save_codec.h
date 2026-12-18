/// @file src/storage/save_codec.h
/// @brief 存档中起始局面与对手配置两个文本字段的编解码。

#pragma once

#include <string>

#include "ai/config.h"
#include "core/game_state.h"

namespace storage::detail {

/// @brief 编码已校验的起始局面，骰子随机流另存为整数列。
[[nodiscard]] std::string encode_start(const core::GameState& state);

/// @brief 解码起始局面，字段之间的一致性由 Game 重演前检查。
/// @throws std::runtime_error 字段格式或取值不合法。
[[nodiscard]] core::GameState decode_start(const std::string& data);

/// @brief 校验配置，仅记录本局生效的算法参数。
/// @throws std::invalid_argument 对手配置无效。
[[nodiscard]] std::string encode_opponent(const ai::PlayerConfig& config);

/// @brief 读取并校验对手配置，不加载外部文件。
/// @throws std::runtime_error 字段格式或对手配置无效。
[[nodiscard]] ai::PlayerConfig decode_opponent(const std::string& data);

}  // namespace storage::detail
