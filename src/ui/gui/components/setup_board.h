/// @file src/ui/gui/components/setup_board.h
/// @brief 布阵棋盘与下方棋托，支持点选和拖放。

#pragma once

#include <QWidget>
#include <optional>

#include "board_art.h"

namespace gui {

/// @brief 棋托显示未放置的棋子，点击带编号的空位可收回对应棋子。
/// @note 点击和拖放都在松开鼠标后才改变布阵。
class SetupBoard : public QWidget {
    Q_OBJECT
public:
    explicit SetupBoard(QWidget* parent = nullptr);

    /// @brief 切换起始三角区，保留已摆棋子的相对位置。
    void set_side(core::Side side);

    /// @brief 把所有棋子收回棋托。
    void clear();
    /// @brief 按编号递增顺序补齐空位，空盘时依次摆放 1 到 6 号。
    void fill_remaining();

    /// @brief 数组下标对应 start_positions，未摆的格子记为 0。
    [[nodiscard]] const core::Board::Layout& pieces() const;
    [[nodiscard]] core::Side side() const;
    [[nodiscard]] int placed_count() const;
    [[nodiscard]] bool on_board(int id) const;
    /// @brief 优先使用手动选择的棋子，否则取棋托中最小的编号。无子可摆时返回 0。
    [[nodiscard]] int current_piece() const;
    /// @brief 取消未完成的操作，返回是否有操作被取消。
    bool cancel_selection();

signals:
    /// @brief 布阵或选中棋子发生变化，通知侧栏刷新。
    void changed();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    bool event(QEvent* event) override;

private:
    struct Press {
        QPoint origin;
        QPoint current;
        int piece;
        bool moved = false;
    };

    BoardArt art_;
    core::Side side_ = core::Side::Red;
    core::Board::Layout pieces_{};
    int selected_ = 0;  ///< 0 表示自动选取，非零表示玩家点选的棋子。
    std::optional<Press> press_;

    void place(int id, int index);
    void take_back(int id);
    void refresh(int selection = 0);
};

}  // namespace gui
