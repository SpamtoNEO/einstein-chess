/// @file src/core/dice.h
/// @brief 骰子面数。

#pragma once

namespace core {

/// @brief 骰子面数；点数取值 1..kDiceFaceCount。
/// @note 枚举棋子编号用 Board::kPiecesPerSide。
inline constexpr int kDiceFaceCount{6};

}  // namespace core
