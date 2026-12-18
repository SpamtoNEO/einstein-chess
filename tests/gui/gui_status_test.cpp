/// @file tests/gui/gui_status_test.cpp
/// @brief 状态栏文案回归：骰点为空时显示 ?，掷骰失败后按钮能恢复。
///
/// 思考阶段缺骰子的快照会被局面校验拒绝，界面收不到这种状态；同一骰点文案
/// 分支在合法布阵局面上仍会走到，可用来验证判空。掷骰失败则通过直接触发槽
/// 模拟阶段错乱，随后的人类回合必须重新点亮按钮。回归背景：见
/// `#gui-status-empty-dice` 与 `#gui-roll-button-stuck`。

#include <QApplication>
#include <QListWidget>
#include <QMetaObject>
#include <QPushButton>
#include <QString>
#include <stdexcept>

#include "ai/ai.h"
#include "ai/opponent.h"
#include "core/game.h"
#include "gui_fixture.h"
#include "qt_wait.h"
#include "storage/save_manager.h"
#include "test_directory.h"
#include "test_support.h"
#include "views/game_widget.h"

using test_support::expect;
using test_support::find_button;
using test_support::has_label;
using test_support::make_ai_thinking_state;

namespace {

// 只提交红方布阵：仍是 LayOut、current_side 为 None、current_dice 为空，
// 但能通过局面校验，因此会走到状态栏的骰点文案。
core::GameState make_layout_state() {
    core::Game game;
    game.prepare_new_game(core::Side::Red);
    game.submit_layout(core::Side::Red, {1, 2, 3, 4, 5, 6});
    return game.get_state();
}

bool load_throws(gui::GameWidget& widget, const core::GameState& state) {
    try {
        widget.load_game_state(state, ai::level_preset(), core::RngState{});
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void check_missing_dice() {
    // 合法布阵局面没有骰子：状态栏仍要刷新完成，并把空点数显示成 ?。
    gui::GameWidget widget;
    widget.set_action_delays(1, 1, 1);
    widget.resize(900, 700);
    widget.show();
    QApplication::processEvents();

    auto* roll = find_button(widget, QStringLiteral("掷骰子"));
    expect(roll != nullptr, "对局页暴露掷骰按钮");

    widget.load_game_state(make_layout_state(), ai::level_preset(), core::RngState{});
    expect(has_label(widget, QStringLiteral("?")), "无骰子局面显示 ? 而不是中止刷新");
    expect(roll != nullptr && !roll->isEnabled(), "无骰子局面不点亮掷骰按钮");

    // 思考阶段缺骰子的快照在入口就被拒绝，界面根本收不到；把它固定成断言，
    // 避免以后把这种快照当成可载入的数据。
    core::GameState missing_dice = make_ai_thinking_state();
    missing_dice.current_dice.reset();
    expect(load_throws(widget, missing_dice), "思考阶段缺骰子在载入时被拒绝");
}

void check_roll_recovery() {
    // 在 AI 思考阶段直接触发掷骰槽，模拟阶段错乱；失败后按钮必须随人类回合恢复。
    // AI 的落子延时给到 3 秒，让「掷骰失败不落子」的断言有足够余量，不受机器卡顿影响。
    gui::GameWidget widget;
    widget.set_action_delays(1, 3000, 1);
    widget.resize(900, 700);
    widget.show();
    QApplication::processEvents();

    auto* history = widget.findChild<QListWidget*>(QStringLiteral("historyList"));
    auto* roll = find_button(widget, QStringLiteral("掷骰子"));
    expect(history != nullptr, "对局页暴露历史列表");
    expect(roll != nullptr, "对局页暴露掷骰按钮");

    int rolls = 0;
    QObject::connect(&widget, &gui::GameWidget::dice_rolled, [&]() { ++rolls; });
    widget.load_game_state(make_ai_thinking_state(), ai::level_preset(), core::RngState{});

    expect(QMetaObject::invokeMethod(&widget, "on_roll_dice_clicked", Qt::DirectConnection),
           "能直接触发掷骰槽");

    expect(test_support::wait_until([&] { return has_label(widget, QStringLiteral("掷骰失败")); },
                                    1000, "掷骰失败提示出现"),
           "非掷骰阶段掷骰会提示失败原因");
    expect(!has_label(widget, QStringLiteral("正在掷骰子")), "失败后文案离开正在掷骰子");
    expect(history != nullptr && history->count() == 0, "掷骰失败不落子");

    // AI 完成这一回合后回合交回人类，按钮必须重新可用，而不是一直灰着。
    expect(test_support::wait_until([&] { return history != nullptr && history->count() == 1; },
                                    8000, "AI 完成该回合"),
           "失败后 AI 回合继续推进");
    expect(test_support::wait_until([&] { return roll != nullptr && roll->isEnabled(); }, 3000,
                                    "掷骰按钮恢复可用"),
           "进入人类掷骰阶段后按钮恢复");
    expect(has_label(widget, QStringLiteral("轮到你了")), "按钮恢复时文案同步为人类回合");
    expect(rolls == 0, "已有骰点的电脑回合和掷骰失败都不播放掷骰声");

    if (!roll) {
        return;
    }
    roll->click();
    expect(test_support::wait_until([&] { return has_label(widget, QStringLiteral("你掷出了")); },
                                    3000, "恢复后能正常掷骰"),
           "恢复后的按钮可以完成一次真实掷骰");
    expect(rolls == 1, "玩家掷骰成功只播放一次");
}

void check_scene_snapshot() {
    // 开局写入可读的现场，掷骰后覆盖同一槽位，供 CLI 续局。
    gui::GameWidget widget;
    widget.set_action_delays(1, 1, 1);
    widget.resize(900, 700);
    widget.show();
    QApplication::processEvents();

    widget.start_new_game(core::Side::Red, {1, 2, 3, 4, 5, 6}, ai::level_preset(ai::Level::Search));

    storage::SaveManager manager(storage::kDefaultSceneDbPath);
    const auto saved = manager.load_game(std::string(storage::kSceneSlot));
    expect(saved && saved->game.get_state().phase == core::Phase::ThrowingDice &&
               ai::same_strategy(saved->opponent, ai::level_preset(ai::Level::Search)) &&
               saved->game.roll_count() == 0,
           "开局现场快照记录待掷骰阶段、对手配置和零次掷骰");

    auto* roll = find_button(widget, QStringLiteral("掷骰子"));
    expect(roll && roll->isEnabled(), "开局可以掷骰");
    if (roll) {
        roll->click();
        expect(
            test_support::wait_until([&] { return has_label(widget, QStringLiteral("你掷出了")); },
                                     3000, "开局首次掷骰完成"),
            "开局首次掷骰成功");
        const auto updated = manager.load_game(std::string(storage::kSceneSlot));
        expect(saved && updated && updated->game.seed() == saved->game.seed() &&
                   updated->game.roll_count() == 1 &&
                   updated->game.get_state().current_dice.has_value() &&
                   updated->game.get_state().phase == core::Phase::Thinking &&
                   updated->game.get_state().current_side == updated->game.get_state().player1_side,
               "同一快照槽位更新为原种子的第一次掷骰和待走子局面");
    }
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const test_support::TestDirectory sandbox;

    check_missing_dice();
    check_roll_recovery();
    check_scene_snapshot();
    return test_support::finish();
}
