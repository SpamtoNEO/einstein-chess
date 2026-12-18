/// @file src/ui/gui/components/move_history.h
/// @brief 只显示本次开局或读档以来的走子记录。

#pragma once

#include <QListWidget>

#include "core/game_state.h"

class QLabel;

namespace gui {

class MoveHistory final : public QListWidget {
public:
    explicit MoveHistory(QWidget* parent = nullptr);

    /// @brief 清空记录并恢复空列表提示。
    void clear_moves();
    /// @brief 落子成功后，用落子前的局面识别走子方和被吃的棋子。
    void append_move(const core::GameState& before, core::Move move);

private:
    QLabel* empty_;
};

}  // namespace gui
