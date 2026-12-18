/// @file tests/gui_game_widget_test.cpp
/// @brief 验证人类在棋盘上点击完成一次走子的完整链路。
///
/// 检查选子、改选、吃子和终局时的界面反馈。
/// 用真实鼠标事件驱动，不直接调用槽函数，这样坐标换算与信号连接也在检查范围内。
/// 载入的局面固定骰点，避免依赖随机骰子。

#include <QApplication>
#include <QCoreApplication>
#include <QKeyEvent>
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
#include "components/result_overlay.h"
#include "core/board.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/types.h"
#include "gui_fixture.h"
#include "qt_wait.h"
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
/// 测试的正方形棋盘从边框内沿开始算格子。
/// 屏幕坐标的横轴对应列 y，纵轴对应行 x。
void click_cell(gui::BoardWidget* board, const core::Pos& pos) {
    const QRect grid = board->contentsRect();
    const int cell = grid.width() / static_cast<int>(core::Board::kSize);
    const QPointF local = grid.topLeft() + QPoint(static_cast<int>(pos.y) * cell + cell / 2,
                                                  static_cast<int>(pos.x) * cell + cell / 2);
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

void check_computer_capture() {
    // 蓝方只剩一枚棋子，唯一走法是进角吃掉红 2。
    auto state = test_support::make_thinking_state(core::Side::Blue, 1);
    test_support::put_piece(state, {1, 0}, core::Side::Blue, 1);
    test_support::put_piece(state, {0, 0}, core::Side::Red, 2);
    gui::GameWidget widget;
    widget.set_action_delays(0, 0, 0);
    auto* history = widget.findChild<QListWidget*>("historyList");
    int captures = 0;
    QObject::connect(&widget, &gui::GameWidget::piece_moved,
                     [&](bool captured, bool won) { captures += captured && !won; });
    widget.load_game_state(state, ai::Level::Random, {});
    test_support::expect(
        history &&
            test_support::wait_until([&] { return history->count() == 1; }, 3000, "电脑吃子") &&
            history->item(0)->text().contains(QStringLiteral("电脑 B1 (1,0)→(0,0) 吃 R2")),
        "电脑落子保留走子方和落子前的目标棋子");
    test_support::expect(captures == 1, "电脑吃子只通知一次，不触发玩家获胜音效");
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const test_support::TestDirectory sandbox;
    check_computer_capture();

    gui::GameWidget widget;
    int moves = 0;
    int captures = 0;
    int victories = 0;
    int rolls = 0;
    QObject::connect(&widget, &gui::GameWidget::piece_moved, [&](bool captured, bool won) {
        ++moves;
        captures += captured;
        victories += won;
    });
    QObject::connect(&widget, &gui::GameWidget::dice_rolled, [&]() { ++rolls; });
    widget.resize(900, 600);
    widget.set_action_delays(1, 5000, 5000);
    widget.show();
    widget.load_game_state(human_turn_state(), ai::Level::Random, core::RngState{});
    app.processEvents();

    auto* board = widget.findChild<gui::BoardWidget*>();
    auto* history = widget.findChild<QListWidget*>("historyList");
    auto* result = widget.findChild<gui::ResultOverlay*>();
    test_support::expect(board != nullptr, "对局页有棋盘控件");
    test_support::expect(history != nullptr, "对局页有历史列表");
    test_support::expect(result != nullptr, "对局页有结算层");
    if (board == nullptr || history == nullptr || result == nullptr) {
        return test_support::finish();
    }

    board->setFixedSize(500, 500);

    // sendEvent 同步完成点击和历史更新，两次点击之间无需等待定时器。
    auto* empty = history->findChild<QLabel*>("emptyHistory");
    test_support::expect(empty && !empty->isHidden() && history->count() == 0,
                         "空提示不占用记录行");
    const int before = history->count();
    click_cell(board, {0, 2});
    click_cell(board, {1, 2});

    test_support::expect(history->count() == before + 1, "点击走子后历史多出一条");
    test_support::expect(empty && empty->isHidden(), "第一手后收起空提示");
    test_support::expect(!result->isVisible(), "普通走子不展示结算层");
    if (history->count() > before) {
        const QString log = history->item(before)->text();
        test_support::expect(log.contains(QStringLiteral("(0,2)→(1,2)")), "历史记录写明起点与终点");
    }

    // 再点一次同一个棋子：它已经不在初始区，这一步不应产生新的历史。
    const int after_move = history->count();
    click_cell(board, {1, 2});
    test_support::expect(history->count() == after_move, "点已走过的棋子不产生新记录");
    test_support::expect(moves == 1 && captures == 0 && victories == 0 && rolls == 0,
                         "读入骰面、选子和无效点击都不重播，普通落子只响一次");

    // 骰点是 3 时只有 3 号可选：点 1 号棋子既不进入选中，也不会把随后的点击当成走子。
    widget.load_game_state(human_turn_state(), ai::Level::Random, core::RngState{});
    test_support::expect(empty && !empty->isHidden(), "读档清空列表后恢复提示");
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
    test_support::expect(captures == 1 && victories == 0, "吃己方棋子也用吃子音效");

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
    test_support::expect(result->isVisible() && test_support::has_label(*result, "你赢了") &&
                             test_support::has_label(*result, "最后一枚"),
                         "吃光对手后说明获胜原因");
    test_support::expect(captures == 2 && victories == 1, "最后一次吃子也有胜利提示");
    auto* review = test_support::find_button(*result, QStringLiteral("查看棋盘"));
    auto* save = test_support::find_button(widget, QStringLiteral("保存"));
    if (review == nullptr) {
        test_support::expect(false, "结算层提供查看棋盘按钮");
        return test_support::finish();
    }
    test_support::expect(
        test_support::wait_until(
            [&] {
                return widget.childAt(review->mapTo(&widget, review->rect().center())) == review;
            },
            3000, "结算层淡入"),
        "淡入后鼠标可以点到查看棋盘按钮");
    review->click();
    test_support::expect(!result->isVisible() && save != nullptr && save->isEnabled() &&
                             history->count() == before_capture + 1,
                         "关闭结算层后保留历史，仍可保存终局");

    // 终局：红 3 走到 (4,4) 直接获胜，状态栏显示获胜文案，掷骰按钮不可再按。
    widget.load_game_state(winning_state(), ai::Level::Random, core::RngState{});
    click_cell(board, {3, 4});
    click_cell(board, {4, 4});
    test_support::expect(test_support::has_label(widget, QString::fromUtf8("获胜")),
                         "终局状态栏显示获胜方");
    auto* roll = test_support::find_button(widget, QString::fromUtf8("掷骰子"));
    test_support::expect(roll != nullptr && !roll->isEnabled(), "终局后掷骰按钮不可用");
    test_support::expect(
        result->isVisible() && test_support::has_label(*result, "红方率先抵达目标角"),
        "进角获胜与吃光获胜显示不同原因");

    // 读回同一终局时，即使上一场动画尚未结束，也应该直接展示棋盘。
    const auto finished = core::apply_move_and_settle(winning_state(), {3, 4}, {4, 4});
    const int before_reload = moves;
    widget.load_game_state(finished, ai::Level::Random, {});
    app.processEvents();
    test_support::expect(!result->isVisible() && test_support::has_label(widget, "红方 获胜"),
                         "终局读档保留胜者，不重播结算");
    test_support::expect(moves == before_reload && victories == 2 && rolls == 0,
                         "读入终局不再发出落子、胜利或掷骰提示");

    auto blue = test_support::make_thinking_state(core::Side::Blue, 3);
    blue.player1_side = core::Side::Blue;
    test_support::put_piece(blue, {0, 1}, core::Side::Blue, 3);
    test_support::put_piece(blue, {4, 0}, core::Side::Red, 1);
    widget.load_game_state(blue, ai::Level::Random, {});
    click_cell(board, {0, 1});
    click_cell(board, {0, 0});
    test_support::expect(result->isVisible() && test_support::has_label(*result, "你赢了") &&
                             test_support::has_label(*result, "蓝方"),
                         "玩家执蓝进角也显示胜利");
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(review, &escape);
    test_support::expect(!result->isVisible(), "Esc 回到终局棋盘");

    // 玩家仍执蓝。红方电脑位于最后一列，只能向下进角。
    auto ai_win = winning_state();
    ai_win.player1_side = core::Side::Blue;
    ai_win.phase = core::Phase::ThrowingDice;
    ai_win.current_dice.reset();
    widget.set_action_delays(1, 1, 1);
    widget.load_game_state(ai_win, ai::Level::Random, {});
    test_support::expect(
        test_support::wait_until([&] { return result->isVisible(); }, 3000, "电脑走完最后一手") &&
            test_support::has_label(*result, "你输了") && history->count() == 1,
        "电脑进角后保留最后一手，按玩家视角显示落败");
    test_support::expect(rolls == 1 && moves == before_reload + 2 && victories == 3,
                         "蓝方玩家获胜也有提示，电脑获胜时只有掷骰和落子声");
    bool left = false;
    QObject::connect(&widget, &gui::GameWidget::exit_to_menu, [&] { left = true; });
    if (auto* exit = test_support::find_button(*result, QStringLiteral("返回主页"))) {
        exit->click();
    }
    test_support::expect(left && !result->isVisible(), "从结算层直接返回主页");

    return test_support::finish();
}
