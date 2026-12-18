/// @file src/ui/gui/components/result_overlay.h
/// @brief 终局时覆盖对局页，展示玩家视角的胜负与原因。

#pragma once

#include <QPixmap>
#include <QVariantAnimation>
#include <QWidget>

#include "core/game_state.h"

class QLabel;
class QPushButton;

namespace gui {

class ResultOverlay : public QWidget {
    Q_OBJECT
public:
    /// @brief 创建隐藏的结算层，与对局页共用布局。
    explicit ResultOverlay(QWidget* parent);

    /// @brief 从已分出胜负的局面读取结果，播放一次动画，等待玩家选择。
    void show_result(const core::GameState& state);

signals:
    /// @brief 玩家选择直接结束本局并返回主页。
    void exit_requested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool focusNextPrevChild(bool next) override;

private:
    QWidget* card_;
    QLabel* title_;
    QLabel* reason_;
    QPushButton* review_;
    QPushButton* exit_;
    QVariantAnimation animation_;
    QPixmap badge_;
    bool won_{false};
};

}  // namespace gui
