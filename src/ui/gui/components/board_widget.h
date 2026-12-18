/// @file src/ui/gui/components/board_widget.h
/// @brief 显示局面与走子提示，向对局页报告玩家点击的格子。

#pragma once

#include <QMouseEvent>
#include <QWidget>
#include <optional>
#include <vector>

#include "board_art.h"
#include "core/game_state.h"
#include "core/types.h"

namespace gui {

/// @brief 绘制和点击共用网格坐标，边框及网格外的余数像素不参与走子。
class BoardWidget : public QWidget {
    Q_OBJECT
public:
    /// @brief 构造棋盘，等待首次 update_state()。
    explicit BoardWidget(QWidget* parent = nullptr);

    /// @brief 保存局面与高亮位置的副本，并请求重绘。
    /// @pre 高亮位置与局面一致。可达落点包含能吃掉己方棋子的格子。
    void update_state(const core::GameState& state, std::optional<core::Pos> selected_pos,
                      const std::vector<core::Pos>& selectable_pieces,
                      const std::vector<core::Pos>& reachable_targets);

signals:
    /// @brief 左键点中棋格时发出。是否允许选子或落子由对局页判断。
    void cell_clicked(core::Pos pos);

protected:
    void paintEvent(QPaintEvent* event) override;

    void mousePressEvent(QMouseEvent* event) override;

private:
    BoardArt art_;
    core::GameState current_state_;          ///< 最近一次 update_state 的整份快照，未刷新前是空盘
    std::optional<core::Pos> selected_pos_;  ///< 当前选中的起点
    std::vector<core::Pos> selectable_pieces_;  ///< 本回合可选棋子位置
    std::vector<core::Pos> reachable_targets_;  ///< 当前选中棋子的可达落点
};

}  // namespace gui
