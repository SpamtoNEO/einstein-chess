/// @file src/core/dice.h
/// @brief 骰子面数。

#pragma once

namespace core {

/// @brief 骰子面数；点数取值 1..kDiceFaceCount。
/// @note 与每方棋子数无关。当前两者都是 6，但规则上不应互相绑定。
inline constexpr int kDiceFaceCount{6};

}  // namespace core
