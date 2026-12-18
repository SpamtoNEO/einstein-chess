/// @file src/ai/opponent.h
/// @brief 对局配置的初值、校验、展示和资源准备。

#pragma once

#include <string>

#include "config.h"

namespace ai {

/// @brief 自定义时沿用同算法的产品默认值，未设档位的算法取自身默认值。
[[nodiscard]] PlayerConfig custom_defaults(SearchKind search);

/// @brief 检查桌面对局允许的参数和权重路径，不读取外部文件。
/// @throws std::invalid_argument 输入无效。
void validate_opponent(const PlayerConfig& config);

/// @brief 校验对手配置并加载所需资源。已结束的对局无需准备。
/// @throws std::invalid_argument 配置无效。
/// @throws std::runtime_error 四子表或权重文件不可用。
void prepare_opponent(const PlayerConfig& config);

/// @brief 比较当前算法使用的参数，忽略其他算法的设置。
[[nodiscard]] bool same_strategy(const PlayerConfig& lhs, const PlayerConfig& rhs);

/// @brief 参数与预设一致时显示预设名，其他组合显示算法和主要参数。
[[nodiscard]] std::string opponent_name(const PlayerConfig& config);

}  // namespace ai
