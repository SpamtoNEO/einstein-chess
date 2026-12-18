/// @file src/ui/gui/components/dice_widget.h
/// @brief 骰子图形控件：把本回合点数画成一颗带点阵的骰子。

#pragma once

#include <QPixmap>
#include <QWidget>
#include <optional>

namespace gui {

/// @brief 只展示 core::Game 给出的点数，掷骰前和回合结束后留空。
class DiceWidget : public QWidget {
    Q_OBJECT
public:
    /// @brief 构造骰盘。
    explicit DiceWidget(QWidget* parent = nullptr);

    /// @brief 接受 1 到 6 或空值，越界点数显示问号。
    void set_dice(std::optional<int> dice);

protected:
    /// @brief 在骰盘中心显示对应骰面。
    void paintEvent(QPaintEvent* event) override;

private:
    QPixmap faces_{QStringLiteral(":/art/dice.png")};
    std::optional<int> current_dice_;
};

}  // namespace gui
