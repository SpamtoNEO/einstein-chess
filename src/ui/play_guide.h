/// @file src/ui/play_guide.h
/// @brief 命令行和图形界面共用的棋规速查。具体操作由各自的界面说明。

#pragma once

namespace ui::guide {

inline constexpr char kGoal[] =
    "红方先走。红棋走到右下角、蓝棋走到左上角即可获胜。吃光对方棋子也能赢。";
inline constexpr char kDirections[] = "每回合走一格。红方向右、下或右下走，蓝方向左、上或左上走。";
inline constexpr char kSelection[] =
    "掷到几就走几号。同号棋子已出局，就从小号和大号中各找最近的一枚，任选其一。";
inline constexpr char kExample[] = "只剩 1、4、5、6 号时，掷出 2 点可以走 1 号或 4 号。";
inline constexpr char kCapture[] = "落点上的棋子会被吃掉，包括自己的棋子。";

}  // namespace ui::guide
