/// @file src/ui/gui/components/board_row.h
/// @brief 在宽屏上把棋盘和侧栏作为整体居中。

#pragma once

#include <QHBoxLayout>
#include <QWidget>

namespace gui {

class BoardRow final : public QHBoxLayout {
public:
    BoardRow(QWidget* board, QWidget* panel, int gap) : panel_(panel) {
        setSpacing(gap);
        addWidget(board, 1);
        addWidget(panel);
    }

    void setGeometry(const QRect& area) override {
        // 棋盘是正方形。多出的宽度留在两侧，避免棋盘和操作区相距过远。
        const int width = area.height() + panel_->maximumWidth() + 2 * spacing();
        const int margin = qMax(0, (area.width() - width) / 2);
        QHBoxLayout::setGeometry(area.adjusted(margin, 0, -margin, 0));
    }

private:
    QWidget* panel_;
};

}  // namespace gui
