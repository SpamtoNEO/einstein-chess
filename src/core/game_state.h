/// @file src/core/game_state.h
/// @brief 对局阶段与局面快照。

#pragma once

#include <cstdint>
#include <optional>

#include "board.h"
#include "dice.h"
#include "rules_view.h"
#include "types.h"

namespace core {

/// @brief 对局阶段。
///
/// 流转：LayOut（双方布阵）→ ThrowingDice（等待当前方掷骰）→ Player1Thinking / Player2Thinking
/// （等待走子）→ 未分胜负回到 ThrowingDice，分出胜负进入 GameOver。
///
/// Player1/Player2 指“轮到哪一方”，与红蓝无关：Player1 是 player1_side 那一方
/// （CLI/GUI 中即人类），Player2 是另一方。先手固定为红方，由 Game::check_both_ready 决定。
/// 数值按声明顺序写入存档；只追加，不重排或删除已有值。
enum class Phase : std::uint8_t {
    LayOut,
    ThrowingDice,
    Player1Thinking,
    Player2Thinking,
    GameOver
};

/// @brief 一局对局的完整快照，也是存档模块序列化的单位。
/// @note 纯数据；单步规则在 core::rules，阶段流转在 core::Game，这里不复制规则。
struct GameState {
    Board board;                        ///< 5x5 棋盘
    Side player1_side{Side::None};      ///< 发起方（CLI/GUI 中即人类）的阵营
    Side current_side{Side::None};      ///< 当前轮到哪一方；布阵阶段为 None
    Phase phase{Phase::LayOut};         ///< 当前阶段
    std::optional<int> current_dice{};  ///< 骰子点数 1..kDiceFaceCount；未掷或结算后为空
    Side winner{Side::None};            ///< 胜者；未分胜负为 None，仅 GameOver 阶段有意义
    bool player1_ready{false};          ///< player1_side 一方是否已提交布阵
    bool player2_ready{false};          ///< 另一方是否已提交布阵

    /// @brief 构造单步规则视图；不包含阶段、胜者与布阵标志。
    [[nodiscard]] rules::RulesView rules_view() const noexcept {
        return {board, current_side, current_dice};
    }
};

}  // namespace core
