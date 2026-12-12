/// @file tests/gui_game_widget_test.cpp
/// @brief 验证人类在棋盘上点击完成一次走子的完整链路。
///
/// 检查选子、改选、吃子和终局时的界面反馈。
/// 用真实鼠标事件驱动，不直接调用槽函数，这样坐标换算与信号连接也在检查范围内。
/// 载入的局面固定为“轮到红方、骰点 3”，避免依赖随机骰子。

#include <QApplication>
#include <QCoreApplication>
#include <QListWidget>
#include <QMouseEvent>
#include <QPointF>
#include <QPushButton>
#include <QString>
#include <tuple>
#include <utility>
#include <vector>

#include "ai/ai.h"
#include "components/board_widget.h"
#include "core/board.h"
#include "core/game_state.h"
#include "core/types.h"
#include "gui_fixture.h"
#include "test_directory.h"
#include "test_support.h"
#include "views/game_widget.h"

namespace {

/// @brief 构造一个轮到红方、骰点为 3 的合法局面。
core::GameState human_turn_state() {
    auto state = test_support::make_thinking_state(core::Side::Red, 3);
    state.board.setup_custom(core::Side::Red, {1, 2, 3, 4, 5, 6});
    state.board.setup_custom(core::Side::Blue, {1, 2, 3, 4, 5, 6});
    return state;
}

/// @brief 向棋盘控件发送一次左键按下，坐标是格子中心。
///
/// 棋盘在测试里固定为 500x500，按棋盘控件的几何约定每格 100 像素、无偏移；
/// 屏幕坐标的横轴对应列 y，纵轴对应行 x。
void click_cell(gui::BoardWidget* board, const core::Pos& pos) {
    constexpr int kCell = 100;
    const QPointF local(pos.y * kCell + kCell / 2.0, pos.x * kCell + kCell / 2.0);
    QMouseEvent press(QEvent::MouseButtonPress, local, board->mapToGlobal(local.toPoint()),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(board, &press);
}

/// @brief 用少量棋子拼出合法局面；用于吃子与终局这类需要特定摆法的用例。
core::GameState sparse_state(const std::vector<std::tuple<core::Pos, core::Side, int>>& pieces,
                             int dice) {
    auto state = test_support::make_thinking_state(core::Side::Red, dice);
    for (const auto& [pos, side, id] : pieces) {
        state.board.at(pos) = core::Piece{side, id};
    }
    return state;
}

/// @brief 红 3 在 (1,2)，蓝 1 在 (2,2)：下一步可以吃掉蓝 1。
core::GameState capture_state() {
    return sparse_state(
        {{core::Pos{1, 2}, core::Side::Red, 3}, {core::Pos{2, 2}, core::Side::Blue, 1}}, 3);
}

/// @brief 红 3 在 (3,4)：下一步走到 (4,4) 即获胜；蓝 1 放在 (4,0) 避开双方目标角。
core::GameState winning_state() {
    return sparse_state(
        {{core::Pos{3, 4}, core::Side::Red, 3}, {core::Pos{4, 0}, core::Side::Blue, 1}}, 3);
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const test_support::TestDirectory sandbox;

    gui::GameWidget widget;
    widget.resize(900, 600);
    widget.set_action_delays(1, 5000, 5000);
    widget.show();
    widget.load_game_state(human_turn_state(), ai::Level::Random, core::RngState{});
    app.processEvents();

    auto* board = widget.findChild<gui::BoardWidget*>();
    auto* history = widget.findChild<QListWidget*>("historyList");
    test_support::expect(board != nullptr, "对局页有棋盘控件");
    test_support::expect(history != nullptr, "对局页有历史列表");
    if (board == nullptr || history == nullptr) {
        return test_support::finish();
    }

    board->setFixedSize(500, 500);

    // sendEvent 同步完成点击和历史更新，两次点击之间无需等待定时器。
    const int before = history->count();
    click_cell(board, {0, 2});
    click_cell(board, {1, 2});

    test_support::expect(history->count() == before + 1, "点击走子后历史多出一条");
    if (history->count() > before) {
        const QString log = history->item(before)->text();
        test_support::expect(log.contains(QStringLiteral("(0,2)→(1,2)")), "历史记录写明起点与终点");
    }

    // 再点一次同一个棋子：它已经不在初始区，这一步不应产生新的历史。
    const int after_move = history->count();
    click_cell(board, {1, 2});
    test_support::expect(history->count() == after_move, "点已走过的棋子不产生新记录");

    // 骰点是 3 时只有 3 号可选：点 1 号棋子既不进入选中，也不会把随后的点击当成走子。
    widget.load_game_state(human_turn_state(), ai::Level::Random, core::RngState{});
    const int before_ignored = history->count();
    click_cell(board, {0, 0});
    click_cell(board, {1, 0});
    test_support::expect(history->count() == before_ignored, "不可选的棋子被忽略");

    // 3 号已被吃掉，红 2 和红 4 都可选。向右能吃己方棋子，向左只能改选。
    const auto two_choices = sparse_state({{core::Pos{1, 1}, core::Side::Red, 2},
                                           {core::Pos{1, 2}, core::Side::Red, 4},
                                           {core::Pos{4, 0}, core::Side::Blue, 1}},
                                          3);
    widget.load_game_state(two_choices, ai::Level::Random, {});
    click_cell(board, {1, 1});
    click_cell(board, {1, 2});
    test_support::expect(
        history->count() == 1 && history->item(0)->text().contains(QStringLiteral("吃 R4")),
        "合法落点优先吃己方棋子，即使目标也可选");

    widget.load_game_state(two_choices, ai::Level::Random, {});
    click_cell(board, {1, 2});
    click_cell(board, {1, 1});
    test_support::expect(history->count() == 0, "反向点击只能改选，不落子");
    click_cell(board, {2, 1});
    test_support::expect(history->count() == 1 &&
                             history->item(0)->text().contains(QStringLiteral("R2 (1,1)→(2,1)")),
                         "改选后从新起点走子");

    // 吃子：红 3 从 (1,2) 走到 (2,2) 吃掉蓝 1，历史要写明被吃的棋子。
    widget.load_game_state(capture_state(), ai::Level::Random, core::RngState{});
    const int before_capture = history->count();
    click_cell(board, {1, 2});
    click_cell(board, {2, 2});
    test_support::expect(history->count() == before_capture + 1, "吃子走子产生一条记录");
    if (history->count() > before_capture) {
        test_support::expect(
            history->item(before_capture)->text().contains(QStringLiteral("吃 B1")),
            "历史记录写明被吃的棋子");
    }

    // 终局：红 3 走到 (4,4) 直接获胜，状态栏显示获胜文案，掷骰按钮不可再按。
    widget.load_game_state(winning_state(), ai::Level::Random, core::RngState{});
    click_cell(board, {3, 4});
    click_cell(board, {4, 4});
    test_support::expect(test_support::has_label(widget, QString::fromUtf8("获胜")),
                         "终局状态栏显示获胜方");
    auto* roll = test_support::find_button(widget, QString::fromUtf8("掷骰子"));
    test_support::expect(roll != nullptr && !roll->isEnabled(), "终局后掷骰按钮不可用");

    return test_support::finish();
}
