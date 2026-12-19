/// @file src/ui/gui/components/move_history.h
/// @brief 显示本局已有的记录和最新走子。

#pragma once

#include <QListWidget>

#include "core/game.h"

class QLabel;
class QResizeEvent;

namespace gui {

class MoveHistory final : public QListWidget {
public:
    explicit MoveHistory(QWidget* parent = nullptr);

    /// @brief 进入对局时替换整张列表，不触发走子动画和声音。
    void reset_moves(const core::Game& game);
    /// @brief 一手成功落子后追加记录。
    void append_move(const core::MoveRecord& record, core::Side human);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    QLabel* empty_;
};

}  // namespace gui
