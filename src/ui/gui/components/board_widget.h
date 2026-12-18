/// @file src/ui/gui/components/board_widget.h
/// @brief 显示局面与走子提示，向对局页报告玩家点击的格子。

#pragma once

#include <QMouseEvent>
#include <QPixmap>
#include <QWidget>
#include <optional>
#include <vector>

#include "core/game_state.h"
#include "core/types.h"

namespace gui {

/// @brief 对局页提供棋盘快照和高亮位置，控件不判断走法是否合法。
///
/// 棋盘内容区以外的金属边框不接收落子。绘制与点击使用相同的网格坐标。
class BoardWidget : public QWidget {
    Q_OBJECT
public:
    /// @brief 构造棋盘，等待首次 update_state()。
    explicit BoardWidget(QWidget* parent = nullptr);

    /// @brief 用一整份对局快照加三组高亮信息刷新界面，内部只做保存并触发重绘。
    /// @param state 当前对局快照，按值复制进成员，调用方之后改动不影响本控件
    /// @param selected_pos 当前选中的棋子坐标；std::nullopt 表示没有选中任何棋子
    /// @param selectable_pieces 本回合规则允许挑选的棋子位置，以细金圈提示
    /// @param reachable_targets
    /// 选中棋子的可达落点：空格画金点，有子的格子画四段短弧，包含可吃的己方棋子
    /// @note 由调用方保证高亮坐标与 state 一致。
    void update_state(const core::GameState& state, std::optional<core::Pos> selected_pos,
                      const std::vector<core::Pos>& selectable_pieces,
                      const std::vector<core::Pos>& reachable_targets);

signals:
    /// @brief 棋盘被点击时发出，携带已换算好的棋盘坐标。
    /// @note 只保证坐标落在棋盘内；是否轮到自己、该格有无棋子，全部由接收方判断。
    void cell_clicked(core::Pos pos);

protected:
    /// @brief 绘制棋盘、棋子和可操作提示。
    void paintEvent(QPaintEvent* event) override;

    /// @brief 把点击位置换算成棋盘坐标并发出 cell_clicked；点在棋盘外则静默忽略。
    void mousePressEvent(QMouseEvent* event) override;

private:
    QPixmap pieces_{QStringLiteral(":/art/pieces.png")};
    QPixmap scaled_pieces_;  ///< 当前格宽和屏幕缩放比例下的红蓝棋子
    QPixmap cloth_{QStringLiteral(":/art/cloth.png")};
    core::GameState current_state_;          ///< 最近一次 update_state 的整份快照，未刷新前是空盘
    std::optional<core::Pos> selected_pos_;  ///< 当前选中的起点
    std::vector<core::Pos> selectable_pieces_;  ///< 本回合可选棋子位置
    std::vector<core::Pos> reachable_targets_;  ///< 当前选中棋子的可达落点
};

}  // namespace gui
