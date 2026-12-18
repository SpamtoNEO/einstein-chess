/// @file src/ui/gui/views/menu_widget.h
/// @brief 主菜单页，提供开局、读档和声音开关。

#pragma once

#include <QWidget>

#include "components/window_actions.h"

namespace gui {

/// @brief 主菜单页：标题、副标题与“开始新游戏 / 读取存档”两个入口。
///
/// 本类不持有任何对局数据，点击按钮只发信号，因此它能在 QStackedWidget 里被反复
/// 换入换出而不需要清理或重置。
class MenuWidget : public QWidget {
    Q_OBJECT
public:
    /// @brief 搭好标题、两个入口按钮与页脚版本号，并把点击翻译成信号。
    /// @param parent 父控件，生命周期交给 Qt 对象树
    /// @param actions 主窗口提供的声音和全屏操作
    explicit MenuWidget(QWidget* parent = nullptr, const WindowActions& actions = {});

signals:
    /// @brief 用户点了“开始新游戏”；接收方负责切换到布阵页。
    void start_game_clicked();
    /// @brief 用户点了“读取存档”；接收方负责弹存档列表并载入选中的记录。
    void load_game_clicked();
};

}  // namespace gui
