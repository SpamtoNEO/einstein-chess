/// @file src/ui/gui/main_window.h
/// @brief 主窗口：用页面栈在菜单页与对局页之间切换，并串起三条流程。

#pragma once

#include <QStackedWidget>
#include <QString>
#include <QWidget>
#include <exception>
#include <functional>

#include "views/game_widget.h"
#include "views/menu_widget.h"

namespace gui {

/// @brief 执行开局动作，把异常转交给错误处理函数，避免穿出 Qt 事件循环。
///
/// 主窗口的开局流程会创建对局、切换页面；对局构造失败必须留在菜单页。
/// 这个边界单独抽出来，测试可以直接注入抛异常的动作，不必打开模态对话框。
/// @param start 开局动作；抛异常时不会继续执行后续页面切换
/// @param on_error 接收 UTF-8 错误文案；未知异常给通用文案
inline void run_guarded_start(const std::function<void()>& start,
                              const std::function<void(const QString&)>& on_error) {
    try {
        start();
    } catch (const std::exception& error) {
        on_error(QString::fromUtf8(error.what()));
    } catch (...) {
        on_error(QStringLiteral("未知错误"));
    }
}

/// @brief 应用主窗口，用 QStackedWidget 在菜单页与对局页之间切换。
///
/// 两个对话框（布阵、存档）与 storage::SaveManager 的使用都集中在本类与 GameWidget 里；
/// 页面自身只发信号、不弹窗，方便单独替换界面而不动流程。
class MainWindow : public QWidget {
    Q_OBJECT
public:
    /// @brief 创建两个页面并接好菜单的三条流程（新游戏 / 读档 / 返回主页）。
    /// @param parent 父控件，通常为 nullptr（顶层窗口）
    explicit MainWindow(QWidget* parent = nullptr);

private:
    /// @brief 切到对局页：先把窗口撑到放得下棋盘与侧栏，再换页。
    /// @note 开局与读档两条流程共用，窗口尺寸规则只写一份；只放大不缩小。
    void show_game_page();

    QStackedWidget* stacked_widget_ = nullptr;  ///< 页面栈，切页只换 currentWidget，不重建页面
    MenuWidget* menu_widget_ = nullptr;         ///< 菜单页，常驻栈中
    GameWidget* game_widget_ = nullptr;         ///< 对局页，常驻栈中，返回主页后 game_ 仍保留
};

}  // namespace gui
