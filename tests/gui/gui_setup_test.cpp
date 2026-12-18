/// @file tests/gui/gui_setup_test.cpp
/// @brief 用实际鼠标事件检查布阵，再从主页进入布阵并启动对局。

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPushButton>
#include <QStackedWidget>

#include "gui_fixture.h"
#include "main_window.h"
#include "qt_wait.h"
#include "test_directory.h"
#include "test_support.h"
#include "views/game_widget.h"
#include "views/menu_widget.h"
#include "views/setup_widget.h"

using test_support::expect;
using test_support::find_button;

namespace {

using Layout = core::Board::Layout;

void mouse(gui::SetupBoard& board, QEvent::Type type, QPoint at) {
    const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const auto held = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, at, board.mapToGlobal(at), button, held, Qt::NoModifier);
    QApplication::sendEvent(&board, &event);
}

void click(gui::SetupBoard& board, QPoint at) {
    mouse(board, QEvent::MouseButtonPress, at);
    mouse(board, QEvent::MouseButtonRelease, at);
}

void drag(gui::SetupBoard& board, QPoint from, QPoint to) {
    const auto before = board.pieces();
    mouse(board, QEvent::MouseButtonPress, from);
    mouse(board, QEvent::MouseMove, to);
    expect(before == board.pieces(), "拖动过程中尚未落子");
    mouse(board, QEvent::MouseButtonRelease, to);
}

void check_placement() {
    gui::SetupBoard board;
    board.resize(420, 520);
    board.show();
    QApplication::processEvents();
    // 此尺寸下棋盘每格 80 像素，棋托每格 68 像素。取各格内部的点。
    const QPoint first(50, 53), second(130, 53), third(210, 53), outside(210, 213);
    const auto seat = [](int id) { return QPoint(40 + (id - 1) * 68, 477); };
    expect(board.pieces() == Layout{} && board.current_piece() == 1, "空盘默认待放 1 号");
    click(board, first);
    drag(board, seat(4), second);
    expect(board.pieces() == Layout{1, 4} && board.current_piece() == 2,
           "点空格自动取子，也能指定拖入");
    click(board, seat(5));
    click(board, third);
    expect(board.pieces() == Layout{1, 4, 5}, "点棋托再点空格放置指定编号");
    drag(board, first, second);
    expect(board.pieces() == Layout{4, 1, 5}, "拖到已有棋子时交换");
    click(board, first);
    click(board, second);
    expect(board.pieces() == Layout{1, 4, 5}, "依次点击两枚棋子交换");
    drag(board, seat(3), second);
    expect(board.pieces() == Layout{1, 3, 5}, "从棋托替换棋子，原棋子回到棋托");
    click(board, seat(3));
    drag(board, first, seat(4));
    expect(board.pieces() == Layout{0, 0, 5}, "点空槽或拖回棋托均能收回棋子");
    drag(board, third, outside);
    drag(board, third, {-7, -8});
    click(board, outside);
    expect(board.pieces() == Layout{0, 0, 5}, "拖出起始区与控件、点击区外都不改变布阵");
    board.set_side(core::Side::Blue);
    click(board, first);
    click(board, {370, 373});
    expect(board.pieces() == Layout{1, 0, 5}, "换边后沿用相对位置，右下角成为第一个格");

    mouse(board, QEvent::MouseButtonPress, seat(6));
    mouse(board, QEvent::MouseMove, {290, 373});
    QEvent lost(QEvent::WindowDeactivate);
    QApplication::sendEvent(&board, &lost);
    mouse(board, QEvent::MouseButtonRelease, {290, 373});
    expect(board.pieces() == Layout{1, 0, 5}, "失去窗口焦点取消拖放");

    click(board, seat(6));
    board.fill_remaining();
    expect(board.pieces() == Layout{1, 2, 5, 3, 4, 6} && board.current_piece() == 0,
           "补齐只填空位，按编号取棋且结束手动选择");
}

void press_button(QWidget& page, const QString& name) {
    auto* button = find_button(page, name);
    if (!button || !button->isEnabled()) {
        expect(false, "找不到可点击的按钮 " + name.toStdString());
        return;
    }
    button->click();
}

void check_window_mode() {
    gui::MainWindow window;
    const auto initial_size = window.size();
    window.showFullScreen();
    window.activateWindow();
    QApplication::processEvents();
    auto* menu = window.findChild<gui::MenuWidget*>();
    auto* setup = window.findChild<gui::SetupWidget*>();
    if (!menu || !setup) {
        expect(false, "主窗口可切换主页和布阵");
        return;
    }
    press_button(*menu, QStringLiteral("窗口"));
    QApplication::processEvents();
    expect(!window.isFullScreen() && window.size() == initial_size, "退出全屏恢复初始窗口大小");
    window.resize(960, 680);
    const auto resized = window.size();
    press_button(*menu, QStringLiteral("开始新游戏"));
    press_button(*setup, QStringLiteral("全屏"));
    QApplication::processEvents();
    expect(
        window.isFullScreen() && find_button(*menu, QStringLiteral("窗口")) && setup->isVisible(),
        "无音频设备也能切换全屏，页面间同步按钮");
    QKeyEvent key(QEvent::KeyPress, Qt::Key_F11, Qt::NoModifier);
    QApplication::sendEvent(setup, &key);
    QApplication::processEvents();
    expect(!window.isFullScreen() && window.size() == resized && setup->isVisible(),
           "F11 恢复调整后的窗口大小并保留当前页");
    press_button(*setup, QStringLiteral("返回主页"));
    press_button(*menu, QStringLiteral("退出游戏"));
    expect(!window.isVisible(), "没有系统标题栏时也可以从主页退出游戏");
}

void check_pages() {
    gui::MainWindow window;
    window.show();
    QApplication::processEvents();
    auto* pages = window.findChild<QStackedWidget*>();
    auto* menu = window.findChild<gui::MenuWidget*>();
    auto* setup = window.findChild<gui::SetupWidget*>();
    auto* game = window.findChild<gui::GameWidget*>();
    auto* board = window.findChild<gui::SetupBoard*>();
    auto* random = setup ? setup->findChild<QPushButton*>(QStringLiteral("random")) : nullptr;
    if (!pages || !menu || !setup || !game || !board || !random) {
        expect(false, "主窗口有完整的三页与布阵棋盘");
        return;
    }
    expect(pages->currentWidget() == menu, "默认展示主页");
    press_button(*menu, QStringLiteral("开始新游戏"));
    expect(pages->currentWidget() == setup && board->side() == core::Side::Red,
           "从主页进入红方布阵");
    // 说明文字也在整行按钮的点击区域内。
    auto* hint = random->findChild<QLabel*>(QStringLiteral("presetHint"));
    if (!hint) {
        expect(false, "预设按钮展示说明");
        return;
    }
    const QPoint center = hint->rect().center();
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        const auto buttons = type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton;
        QMouseEvent event(type, center, hint->mapToGlobal(center), Qt::LeftButton, buttons,
                          Qt::NoModifier);
        QApplication::sendEvent(hint, &event);
    }
    expect(random->isChecked(), "点击说明文字也选中对应的预设");
    press_button(*setup, QStringLiteral("摆上默认"));
    expect(board->pieces() == Layout{1, 2, 3, 4, 5, 6}, "默认顺序与原版相同");
    press_button(*setup, QStringLiteral("收回全部"));
    board->setFixedSize(420, 520);
    click(*board, {50, 53});
    expect(test_support::has_label(*setup, QStringLiteral("待放 2 号")),
           "放下一枚后提示下一枚编号");
    click(*board, {50, 53});
    expect(test_support::has_label(*setup, QStringLiteral("移动 1 号")),
           "点已有棋子时区分移动和待放");
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(board, &escape);
    expect(pages->currentWidget() == setup && board->current_piece() == 2,
           "有选中棋子时 Esc 只取消选择");
    auto* partial = find_button(*setup, QStringLiteral("还差 5 枚"));
    expect(partial && !partial->isEnabled(), "未摆完时不能开始");
    press_button(*setup, QStringLiteral("蓝方\n后手 · 右下"));
    expect(board->side() == core::Side::Blue && board->pieces() == Layout{1}, "阵营按钮保留布阵");
    press_button(*setup, QStringLiteral("补齐剩余"));
    auto* complete = find_button(*setup, QStringLiteral("补齐剩余"));
    expect(board->pieces() == Layout{1, 2, 3, 4, 5, 6} && complete && complete->isHidden() &&
               find_button(*setup, QStringLiteral("开始对局")),
           "部分布阵可以一键补齐，摆满后隐藏补齐按钮");
    press_button(*setup, QStringLiteral("红方\n先手 · 左上"));
    QApplication::sendEvent(board, &escape);
    expect(pages->currentWidget() == menu, "没有选中棋子时 Esc 返回主页");
    press_button(*menu, QStringLiteral("开始新游戏"));
    expect(board->placed_count() == 0, "重新进入时清空未完成布阵");
    press_button(*setup, QStringLiteral("返回主页"));
    expect(pages->currentWidget() == menu, "布阵页可以直接返回主页");
    press_button(*menu, QStringLiteral("开始新游戏"));
    press_button(*setup, QStringLiteral("按默认布阵开局"));
    const auto entered = [&] { return pages->currentWidget() == game && pages->isEnabled(); };
    expect(test_support::wait_until(entered, 5000, "默认布阵开局") &&
               board->pieces() == Layout{1, 2, 3, 4, 5, 6},
           "空盘可直接开局");
    press_button(*game, QStringLiteral("返回主页"));
    press_button(*menu, QStringLiteral("开始新游戏"));
    for (const QPoint point : {QPoint(50, 213), QPoint(130, 133), QPoint(50, 133), QPoint(210, 53),
                               QPoint(130, 53), QPoint(50, 53)}) {
        click(*board, point);
    }
    auto* start = find_button(*setup, QStringLiteral("开始对局"));
    expect(start && start->isEnabled() && board->pieces() == Layout{6, 5, 4, 3, 2, 1},
           "连续点六格完成自选阵型");
    if (start) {
        start->click();
    }
    expect(test_support::wait_until(entered, 5000, "自选布阵开局"), "完整布阵进入对局");
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    const test_support::TestDirectory sandbox;
    test_support::apply_gui_theme(app);
    check_window_mode();
    check_placement();
    check_pages();
    return test_support::finish();
}
