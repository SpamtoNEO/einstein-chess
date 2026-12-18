/// @file tests/gui/gui_reconcile_test.cpp
/// @brief 电脑回合回归，覆盖按阶段续跑、异常中止、撤销任务和拒收过期结果。

#include <QApplication>
#include <QListWidget>
#include <QMetaObject>
#include <QPushButton>
#include <memory>

#include "ai/ai.h"
#include "components/board_widget.h"
#include "core/game.h"
#include "gui_fixture.h"
#include "qt_wait.h"
#include "services/ai_worker.h"
#include "test_directory.h"
#include "test_support.h"
#include "views/game_widget.h"

using test_support::expect;
using test_support::find_button;
using test_support::has_label;
using test_support::make_ai_thinking_state;

namespace {

/// @brief 控制结果的送达顺序，确保同一份存档连读两次时连合法的旧走法也会被丢弃。
void check_stale_reply(const core::GameState& thinking) {
    using gui::AiResult;
    using gui::AiTask;
    std::shared_ptr<AiTask> current;
    gui::GameWidget widget;
    widget.set_action_delays(0, 0, 0);
    auto* history = widget.findChild<QListWidget*>("historyList");
    expect(history != nullptr, "重读用例找到历史列表");
    if (!history) {
        return;
    }

    // 只在本用例中代替工作线程接单，仍通过 Qt 队列投递给真实的结果槽。
    QObject::disconnect(&widget, &gui::GameWidget::ai_requested, nullptr, nullptr);
    QObject::connect(&widget, &gui::GameWidget::ai_requested,
                     [&](const auto& task) { current = task; });
    auto reply = [&](const std::shared_ptr<AiTask>& task, const AiResult& result) {
        expect(QMetaObject::invokeMethod(&widget, "on_ai_finished", Qt::QueuedConnection,
                                         Q_ARG(std::shared_ptr<AiTask>, task),
                                         Q_ARG(AiResult, result)),
               "结果可投递到界面线程");
    };

    constexpr core::RngState rng{123, 1};
    ai::PlayerConfig config{ai::SearchKind::Mcts};
    config.mcts.playouts = 39;
    widget.load_game_state(thinking, ai::Opponent(config), rng);
    const auto first = current;
    expect(first && first->seed == rng.seed && test_support::same_state(first->state, thinking),
           "读取已掷骰存档时立即提交原局面与种子");
    if (!first) {
        return;
    }
    expect(first->opponent.config().search == ai::SearchKind::Mcts &&
               first->opponent.config().mcts.playouts == 39,
           "选步任务收到自定义参数");
    const core::Move move{{4, 4}, {3, 3}};
    reply(first, move);
    widget.load_game_state(thinking, ai::Opponent(config), rng);
    expect(first->cancelled && current != first, "再次读入相同存档也要取消旧任务");
    test_support::spin_events(5);
    expect(history->count() == 0, "旧任务的合法走法不能落在新局上");
    reply(first, QStringLiteral("旧任务失败"));
    test_support::spin_events(5);
    expect(!has_label(widget, QStringLiteral("对局异常")), "旧任务的错误不能中止新局");
    reply(current, move);
    expect(test_support::wait_until([&] { return history->count() == 1; }, 3000, "当前任务落子"),
           "重读后只接收当前任务的结果");
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const test_support::TestDirectory sandbox;

    const core::GameState thinking = make_ai_thinking_state();
    check_stale_reply(thinking);

    {
        // 电脑已经掷骰，载入后应直接走子。
        gui::GameWidget widget;
        widget.set_action_delays(1, 1, 1);
        widget.resize(900, 700);
        widget.show();
        app.processEvents();

        auto* history = widget.findChild<QListWidget*>("historyList");
        expect(history != nullptr, "对局页暴露历史列表");
        widget.load_game_state(thinking, ai::kDefaultLevel, core::RngState{});

        expect(test_support::wait_until([&] { return history != nullptr && history->count() == 1; },
                                        3000, "载入后 AI 完成该回合"),
               "载入电脑已掷骰的存档后 AI 补完该回合");
        expect(test_support::wait_until(
                   [&] { return has_label(widget, QString::fromUtf8("轮到你了")); }, 3000,
                   "状态文案回到人类回合"),
               "载入后状态文案回到人类回合");
    }

    {
        // 用合法局面 + 非法档位触发 decide_move 的异常。不能用缺子或已满足胜利
        // 条件的快照：load_game_state 会先做局面校验，这类数据在入口就被拒绝，
        // 测不到工作线程的异常传递。非法枚举值能通过局面校验。
        gui::GameWidget widget;
        widget.set_action_delays(1, 1, 1);
        widget.resize(900, 700);
        widget.show();
        app.processEvents();

        auto* history = widget.findChild<QListWidget*>("historyList");
        auto* board = widget.findChild<gui::BoardWidget*>();
        auto* roll = find_button(widget, "掷骰子");
        auto* save = find_button(widget, "保存");
        expect(history != nullptr, "对局页暴露历史列表");
        expect(board != nullptr, "对局页暴露棋盘");
        expect(roll != nullptr, "对局页暴露掷骰按钮");
        expect(save != nullptr, "对局页暴露保存按钮");
        widget.load_game_state(thinking, static_cast<ai::Level>(99), core::RngState{});

        expect(test_support::wait_until(
                   [&] { return has_label(widget, QString::fromUtf8("对局异常")); }, 3000,
                   "AI 抛异常时中止对局"),
               "AI 抛异常时中止对局，不伪造放弃回合");
        expect(history != nullptr && history->count() == 0, "异常发生在选子前，不落子");
        expect(!has_label(widget, QString::fromUtf8("轮到你了")), "中止态不把回合交给人类");
        expect(board != nullptr && !board->isEnabled(), "中止态禁用棋盘");
        expect(roll != nullptr && !roll->isEnabled(), "中止态禁用掷骰按钮");
        expect(save != nullptr && !save->isEnabled(), "中止态禁用保存按钮");

        // 中止态必须能被下一次读档清除，否则玩家只能重启程序。
        widget.load_game_state(thinking, ai::kDefaultLevel, core::RngState{});
        expect(test_support::wait_until([&] { return history != nullptr && history->count() == 1; },
                                        3000, "中止后读档能继续完成回合"),
               "合法读档清除中止态");
        expect(test_support::wait_until(
                   [&] { return has_label(widget, QString::fromUtf8("轮到你了")); }, 3000,
                   "恢复后状态文案回到人类回合"),
               "恢复后回到人类回合");
        expect(board != nullptr && board->isEnabled(), "恢复后启用棋盘");
        expect(roll != nullptr && roll->isEnabled(), "恢复后启用掷骰按钮");
        expect(save != nullptr && save->isEnabled(), "恢复后启用保存按钮");
    }

    {
        // 旧回调和新局掷骰都在短延迟后到期。若旧回调未取消，电脑会跳过思考停顿。
        gui::GameWidget widget;
        widget.set_action_delays(1, 30, 600);
        widget.resize(900, 700);
        widget.show();
        app.processEvents();

        auto* history = widget.findChild<QListWidget*>("historyList");
        expect(history != nullptr, "对局页暴露历史列表");
        widget.load_game_state(thinking, ai::kDefaultLevel, core::RngState{});
        widget.start_new_game(core::Side::Blue, {1, 2, 3, 4, 5, 6}, ai::Level::Search);

        expect(test_support::wait_until([&] { return has_label(widget, QStringLiteral("思考中")); },
                                        3000, "新局掷骰完成"),
               "新局先进入思考阶段");
        expect(test_support::expect_remains_false(
                   [&] { return history != nullptr && history->count() > 0; }, 120,
                   "新局思考延迟前出现 AI 落子"),
               "新局取消上一局排队的 AI 动作");
        expect(test_support::wait_until([&] { return history != nullptr && history->count() == 1; },
                                        3000, "新局中 AI 正常走一手"),
               "新局中 AI 只走一手");
        // 新局里 AI 只有第一手（红方）该动，之后轮到人类蓝方；再等一个窗口确认没有第二手。
        expect(test_support::expect_remains_false(
                   [&] { return history != nullptr && history->count() > 1; }, 250,
                   "同一人类回合内出现第二次 AI 落子"),
               "新局不额外排队 AI 回合");
    }

    {
        // 返回主页必须停掉已经排队的 AI 动作：否则玩家切回菜单后，AI 仍在后台
        // 修改一个既看不到、也没有“继续对局”入口的局面。
        gui::GameWidget widget;
        widget.set_action_delays(1, 150, 150);
        widget.resize(900, 700);
        widget.show();
        app.processEvents();

        auto* history = widget.findChild<QListWidget*>("historyList");
        auto* exit = find_button(widget, "返回主页");
        expect(history != nullptr, "对局页暴露历史列表");
        expect(exit != nullptr, "对局页暴露返回主页按钮");
        std::shared_ptr<gui::AiTask> task;
        QObject::connect(&widget, &gui::GameWidget::ai_requested,
                         [&](const auto& request) { task = request; });
        widget.load_game_state(thinking, ai::kDefaultLevel, core::RngState{});
        if (!exit) {
            return test_support::finish();
        }
        exit->click();
        expect(task && task->cancelled, "返回主页时通知搜索停止");

        expect(test_support::expect_remains_false(
                   [&] { return history != nullptr && history->count() > 0; }, 300,
                   "返回主页后出现 AI 落子"),
               "返回主页取消排队动作");
    }

    return test_support::finish();
}
