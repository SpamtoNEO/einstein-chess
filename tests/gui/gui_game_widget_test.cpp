/// @file tests/gui/gui_game_widget_test.cpp
/// @brief 用鼠标事件验证棋盘点击、走子、记录、音效通知和胜负展示。

#include <QApplication>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPointF>
#include <QPushButton>
#include <QScrollBar>
#include <QString>
#include <tuple>
#include <vector>

#include "ai/ai.h"
#include "components/board_art.h"
#include "components/board_widget.h"
#include "components/move_history.h"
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

using test_support::expect;

namespace {

core::GameState human_turn_state() {
    auto state = test_support::make_thinking_state(core::Side::Red, 3);
    state.board.setup_custom(core::Side::Red, {1, 2, 3, 4, 5, 6});
    state.board.setup_custom(core::Side::Blue, {1, 2, 3, 4, 5, 6});
    return state;
}

// 点击格子中心，避开边缘像素。
void click_cell(gui::BoardWidget* board, core::Pos pos) {
    const gui::BoardGeometry geometry(board->contentsRect());
    const QPointF local = geometry.cell(pos).center();
    QMouseEvent press(QEvent::MouseButtonPress, local, board->mapToGlobal(local.toPoint()),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(board, &press);
}

core::GameState sparse_state(const std::vector<std::tuple<core::Pos, core::Side, int>>& pieces,
                             int dice) {
    auto state = test_support::make_thinking_state(core::Side::Red, dice);
    for (const auto& [pos, side, id] : pieces) {
        state.board.at(pos) = core::Piece{side, id};
    }
    return state;
}

// 吃掉蓝方最后一子即可获胜。
core::GameState capture_state() {
    return sparse_state(
        {{core::Pos{1, 2}, core::Side::Red, 3}, {core::Pos{2, 2}, core::Side::Blue, 1}}, 3);
}

// 蓝方仍有棋子，红方靠进角获胜。
core::GameState winning_state() {
    return sparse_state(
        {{core::Pos{3, 4}, core::Side::Red, 3}, {core::Pos{4, 0}, core::Side::Blue, 1}}, 3);
}

void check_history_resize() {
    gui::MoveHistory history;
    history.resize(350, 300);
    history.show();
    const core::MoveRecord record{1, {{0, 0}, {1, 1}}, {core::Side::Red, 1}, {}};
    for (int i = 0; i < 32; ++i) {
        history.append_move(record, core::Side::Red);
    }
    QCoreApplication::processEvents();
    auto* bar = history.verticalScrollBar();
    const int old_max = bar->maximum();
    expect(old_max > 2 && bar->value() == old_max, "追加记录后显示最新一手");

    history.resize(350, 140);
    QCoreApplication::processEvents();
    expect(bar->maximum() > old_max && bar->value() == bar->maximum(), "缩小窗口后仍显示最新一手");

    history.resize(350, 300);
    QCoreApplication::processEvents();
    bar->setValue(2);
    history.resize(350, 140);
    QCoreApplication::processEvents();
    expect(bar->value() == 2, "回看较早的走子时，缩小窗口保留阅读位置");
}

void check_computer_capture() {
    // 蓝方只剩一枚棋子，唯一走法是进角吃掉红 2。
    auto state = test_support::make_thinking_state(core::Side::Blue, 1);
    test_support::put_piece(state, {1, 0}, core::Side::Blue, 1);
    test_support::put_piece(state, {0, 0}, core::Side::Red, 2);
    gui::GameWidget widget;
    widget.set_action_delays(0, 0, 0);
    auto* history = widget.findChild<QListWidget*>(QStringLiteral("historyList"));
    int captures = 0;
    QObject::connect(&widget, &gui::GameWidget::piece_moved,
                     [&](bool captured, bool won) { captures += captured && !won; });
    widget.load_game_state(state, ai::PlayerConfig{ai::SearchKind::Random}, {});
    expect(history &&
               test_support::wait_until([&] { return history->count() == 1; }, 3000, "电脑吃子") &&
               history->item(0)->text().contains(QStringLiteral("电脑 B1 (1,0)→(0,0) 吃 R2")),
           "电脑落子保留走子方和落子前的目标棋子");
    expect(captures == 1, "电脑吃子只通知一次，不触发玩家获胜音效");
}

// 同一个对局页会反复读档。每个场景单独统计信号，便于核对是否重复播放。
struct GamePage {
    struct Events {
        int moves = 0;
        int captures = 0;
        int victories = 0;
        int rolls = 0;
        bool left = false;
    } events;

    gui::GameWidget widget;
    gui::BoardWidget* board = widget.findChild<gui::BoardWidget*>();
    QListWidget* history = widget.findChild<QListWidget*>(QStringLiteral("historyList"));
    gui::ResultOverlay* result = widget.findChild<gui::ResultOverlay*>();
    QPushButton* review =
        result ? test_support::find_button(*result, QStringLiteral("查看棋盘")) : nullptr;

    GamePage() {
        QObject::connect(&widget, &gui::GameWidget::piece_moved, [this](bool captured, bool won) {
            ++events.moves;
            events.captures += captured;
            events.victories += won;
        });
        QObject::connect(&widget, &gui::GameWidget::dice_rolled, [this] { ++events.rolls; });
        QObject::connect(&widget, &gui::GameWidget::exit_to_menu, [this] { events.left = true; });
        widget.resize(900, 600);
        widget.show();
    }

    bool ready() const {
        expect(board != nullptr, "对局页有棋盘控件");
        expect(history != nullptr, "对局页有历史列表");
        expect(result != nullptr, "对局页有结算层");
        expect(review != nullptr, "结算层提供查看棋盘按钮");
        return board && history && result && review;
    }

    void start(const core::GameState& state) {
        events = {};
        widget.set_action_delays(1, 5000, 5000);
        widget.load_game_state(state, ai::PlayerConfig{ai::SearchKind::Random}, {});
    }
};

void check_move_and_reload(GamePage& page) {
    page.start(human_turn_state());
    QApplication::processEvents();

    // sendEvent 同步完成点击和历史更新，两次点击之间无需等待定时器。
    auto* empty = page.history->findChild<QLabel*>(QStringLiteral("emptyHistory"));
    expect(empty && !empty->isHidden() && page.history->count() == 0, "空提示不占用记录行");
    const int before = page.history->count();
    click_cell(page.board, {0, 2});
    click_cell(page.board, {1, 2});

    expect(page.history->count() == before + 1, "点击走子后历史多出一条");
    expect(empty && empty->isHidden(), "第一手后收起空提示");
    expect(!page.result->isVisible(), "普通走子不展示结算层");
    if (page.history->count() > before) {
        const auto log = page.history->item(before)->text();
        expect(log.contains(QStringLiteral("(0,2)→(1,2)")), "历史记录写明起点与终点");
    }

    // 落子后已轮到电脑，再点同一枚棋子也不能重复落子。
    const int after_move = page.history->count();
    click_cell(page.board, {1, 2});
    expect(page.history->count() == after_move, "点已走过的棋子不产生新记录");
    expect(page.events.moves == 1 && page.events.captures == 0 && page.events.victories == 0 &&
               page.events.rolls == 0,
           "读入骰面、选子和无效点击都不重播，普通落子只响一次");

    // 骰点是 3 时只有 3 号可选：点 1 号棋子既不进入选中，也不会把随后的点击当成走子。
    page.widget.load_game_state(human_turn_state(), ai::PlayerConfig{ai::SearchKind::Random},
                                core::RngState{});
    expect(empty && !empty->isHidden(), "读档清空列表后恢复提示");
    const int before_ignored = page.history->count();
    click_cell(page.board, {0, 0});
    click_cell(page.board, {1, 0});
    expect(page.history->count() == before_ignored, "不可选的棋子被忽略");
}

void check_capture_or_reselect(GamePage& page) {
    // 3 号已被吃掉，红 2 和红 4 都可选。向右能吃己方棋子，向左只能改选。
    const auto two_choices = sparse_state({{core::Pos{1, 1}, core::Side::Red, 2},
                                           {core::Pos{1, 2}, core::Side::Red, 4},
                                           {core::Pos{4, 0}, core::Side::Blue, 1}},
                                          3);
    page.start(two_choices);
    click_cell(page.board, {1, 1});
    const auto warning = QStringLiteral("吃掉");
    expect(test_support::has_label(page.widget, warning), "选中的棋子可以自吃时提醒玩家");
    click_cell(page.board, {1, 1});
    expect(!test_support::has_label(page.widget, warning), "取消选择后恢复掷骰提示");
    click_cell(page.board, {1, 1});
    click_cell(page.board, {1, 2});
    expect(page.history->count() == 1 &&
               page.history->item(0)->text().contains(QStringLiteral("吃 R4")),
           "合法落点优先吃己方棋子，即使目标也可选");
    expect(page.events.captures == 1 && page.events.victories == 0, "吃己方棋子也用吃子音效");

    page.widget.load_game_state(two_choices, ai::PlayerConfig{ai::SearchKind::Random}, {});
    click_cell(page.board, {1, 2});
    expect(!test_support::has_label(page.widget, warning), "只能改选时不提示自吃");
    click_cell(page.board, {1, 1});
    expect(page.history->count() == 0, "反向点击只能改选，不落子");
    click_cell(page.board, {2, 1});
    expect(page.history->count() == 1 &&
               page.history->item(0)->text().contains(QStringLiteral("R2 (1,1)→(2,1)")),
           "改选后从新起点走子");
}

void check_capture_and_review(GamePage& page) {
    // 吃子：红 3 从 (1,2) 走到 (2,2) 吃掉蓝 1，历史要写明被吃的棋子。
    page.start(capture_state());
    page.widget.resize(1366, 768);
    QApplication::processEvents();
    expect(page.board->width() > page.board->height(), "宽窗口里能在居中的棋盘上落子");
    const int before_capture = page.history->count();
    click_cell(page.board, {1, 2});
    click_cell(page.board, {2, 2});
    expect(page.history->count() == before_capture + 1, "吃子走子产生一条记录");
    if (page.history->count() > before_capture) {
        expect(page.history->item(before_capture)->text().contains(QStringLiteral("吃 B1")),
               "历史记录写明被吃的棋子");
    }
    expect(page.result->isVisible() &&
               test_support::has_label(*page.result, QStringLiteral("你赢了")) &&
               test_support::has_label(*page.result, QStringLiteral("最后一枚")),
           "吃光对手后说明获胜原因");
    expect(page.events.captures == 1 && page.events.victories == 1, "最后一次吃子也有胜利提示");
    // 在第一帧就最小化。恢复后仍应走完淡入，不能留下一层透明遮罩。
    page.widget.showMinimized();
    QApplication::processEvents();
    page.widget.showNormal();
    QApplication::processEvents();
    auto* save = test_support::find_button(page.widget, QStringLiteral("保存"));
    expect(test_support::wait_until(
               [&] {
                   return page.widget.childAt(page.review->mapTo(
                              &page.widget, page.review->rect().center())) == page.review;
               },
               3000, "结算层淡入"),
           "淡入后鼠标可以点到查看棋盘按钮");
    auto* exit = test_support::find_button(*page.result, QStringLiteral("返回主页"));
    if (exit) {
        page.review->setFocus();
        QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
        QApplication::sendEvent(page.review, &tab);
        expect(exit->hasFocus(), "从查看棋盘按 Tab 切到结算卡片的返回主页");
        QApplication::sendEvent(exit, &tab);
        expect(page.review->hasFocus(), "再次按 Tab 留在结算卡片");
        QKeyEvent backtab(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier);
        QApplication::sendEvent(page.review, &backtab);
        expect(exit->hasFocus(), "反向切换焦点也不会选中棋盘后的操作");
    } else {
        expect(false, "结算卡片提供返回主页");
    }
    page.review->click();
    expect(!page.result->isVisible() && save != nullptr && save->isEnabled() &&
               page.history->count() == before_capture + 1,
           "关闭结算层后保留历史，仍可保存终局");
}

void check_corner_win_and_reload(GamePage& page) {
    // 终局：红 3 走到 (4,4) 直接获胜，状态栏显示获胜文案，掷骰按钮不可再按。
    page.start(winning_state());
    click_cell(page.board, {3, 4});
    click_cell(page.board, {4, 4});
    expect(test_support::has_label(page.widget, QStringLiteral("获胜")), "终局状态栏显示获胜方");
    auto* roll = test_support::find_button(page.widget, QStringLiteral("掷骰子"));
    expect(roll != nullptr && !roll->isEnabled(), "终局后掷骰按钮不可用");
    expect(page.result->isVisible() &&
               test_support::has_label(*page.result, QStringLiteral("红方率先抵达目标角")),
           "进角获胜与吃光获胜显示不同原因");

    // 读回同一终局时，即使上一场动画尚未结束，也应该直接展示棋盘。
    const auto finished = core::apply_move_and_settle(winning_state(), {3, 4}, {4, 4});
    const int before_reload = page.events.moves;
    page.widget.load_game_state(finished, ai::PlayerConfig{ai::SearchKind::Random}, {});
    QApplication::processEvents();
    expect(!page.result->isVisible() &&
               test_support::has_label(page.widget, QStringLiteral("红方 获胜")),
           "终局读档保留胜者，不重播结算");
    expect(
        page.events.moves == before_reload && page.events.victories == 1 && page.events.rolls == 0,
        "读入终局不再发出落子、胜利或掷骰提示");
}

void check_blue_player(GamePage& page) {
    auto blue = test_support::make_thinking_state(core::Side::Blue, 3);
    blue.player1_side = core::Side::Blue;
    test_support::put_piece(blue, {0, 1}, core::Side::Blue, 3);
    test_support::put_piece(blue, {4, 0}, core::Side::Red, 1);
    page.start(blue);
    click_cell(page.board, {0, 1});
    click_cell(page.board, {0, 0});
    expect(page.result->isVisible() &&
               test_support::has_label(*page.result, QStringLiteral("你赢了")) &&
               test_support::has_label(*page.result, QStringLiteral("蓝方")),
           "玩家执蓝进角也显示胜利");
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(page.review, &escape);
    expect(!page.result->isVisible(), "Esc 回到终局棋盘");

    // 玩家仍执蓝。红方电脑位于最后一列，只能向下进角。
    auto ai_win = winning_state();
    ai_win.player1_side = core::Side::Blue;
    ai_win.phase = core::Phase::ThrowingDice;
    ai_win.current_dice.reset();
    page.widget.set_action_delays(1, 1, 1);
    page.widget.load_game_state(ai_win, ai::PlayerConfig{ai::SearchKind::Random}, {});
    expect(test_support::wait_until([&] { return page.result->isVisible(); }, 3000,
                                    "电脑走完最后一手") &&
               test_support::has_label(*page.result, QStringLiteral("你输了")) &&
               page.history->count() == 1,
           "电脑进角后保留最后一手，按玩家视角显示落败");
    expect(page.events.rolls == 1 && page.events.moves == 2 && page.events.victories == 1,
           "蓝方玩家获胜也有提示，电脑获胜时只有掷骰和落子声");
    if (auto* exit = test_support::find_button(*page.result, QStringLiteral("返回主页"))) {
        exit->click();
    }
    expect(page.events.left && !page.result->isVisible(), "从结算层直接返回主页");
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const test_support::TestDirectory sandbox;
    test_support::apply_gui_theme(app);
    check_history_resize();
    check_computer_capture();

    GamePage page;
    if (page.ready()) {
        check_move_and_reload(page);
        check_capture_or_reselect(page);
        check_capture_and_review(page);
        check_corner_win_and_reload(page);
        check_blue_player(page);
    }
    return test_support::finish();
}
