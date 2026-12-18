/// @file src/ui/gui/dialogs/help_dialog.h
/// @brief 游戏内的棋规和操作说明。

#pragma once

#include "panel_dialog.h"

namespace gui {

/// @brief 从布阵页打开时优先显示摆棋方法，其他页面默认展示走棋示例。
class HelpDialog final : public PanelDialog {
public:
    enum class Topic { Play, Setup };

    explicit HelpDialog(QWidget* parent, Topic initial = Topic::Play);
};

}  // namespace gui
