/// @file tests/gui/gui_dialogs_test.cpp
/// @brief 读档续玩、游戏帮助与模态期间的电脑回合暂停。

#include <QApplication>
#include <QDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QStackedWidget>
#include <QString>
#include <QTimer>
#include <QWidget>
#include <optional>

#include "ai/ai.h"
#include "ai/ntuple.h"
#include "components/board_widget.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/types.h"
#include "dialogs/help_dialog.h"
#include "dialogs/save_load_dialog.h"
#include "gui_fixture.h"
#include "main_window.h"
#include "qt_wait.h"
#include "storage/save_manager.h"
#include "test_directory.h"
#include "test_support.h"
#include "views/game_widget.h"
#include "views/menu_widget.h"
#include "views/setup_widget.h"

using test_support::expect;
using test_support::find_button;
using test_support::has_label;
using test_support::make_ai_thinking_state;

namespace {

// 保存对话框有自己的事件循环。确认和取消都要验证电脑在弹窗期间暂停。
void check_save_pause(bool accept) {
    const test_support::TestDirectory sandbox;
    gui::GameWidget widget;
    constexpr int kDelayMs = 100;
    widget.set_action_delays(1, kDelayMs, kDelayMs);
    widget.resize(900, 700);
    widget.show();
    auto* history = widget.findChild<QListWidget*>(QStringLiteral("historyList"));
    auto* save = find_button(widget, QStringLiteral("保存"));
    expect(history && save, "保存暂停用例找到历史列表和保存按钮");
    if (!history || !save) {
        return;
    }
    const auto thinking = make_ai_thinking_state();
    ai::PlayerConfig config{ai::SearchKind::Graph};
    config.graph.max_nodes = 31;
    config.use_endgame_table = false;
    widget.load_game_state(thinking, config, core::RngState{});

    bool opened = false;
    QTimer::singleShot(0, &widget, [&] {
        auto* dialog = qobject_cast<gui::SaveLoadDialog*>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        opened = true;
        expect(test_support::expect_remains_false([&] { return history->count() != 0; },
                                                  kDelayMs * 3, "保存期间电脑走子"),
               "对话框打开期间电脑保持暂停");
        if (!accept) {
            dialog->reject();
            return;
        }
        auto* input = dialog->findChild<QLineEdit*>();
        auto* confirm = find_button(*dialog, QStringLiteral("保存"));
        expect(input && confirm, "保存对话框有名称输入框和确认按钮");
        if (!input || !confirm) {
            dialog->reject();
            return;
        }
        input->setText(QStringLiteral("paused"));
        confirm->click();
    });
    save->click();
    expect(opened, "点击保存后弹出对话框");
    storage::SaveManager manager(storage::kDefaultDbPath);
    const auto entries = manager.list_saves();
    if (accept) {
        expect(entries.size() == 1 && entries.front().name == "paused", "以输入的名称保存一局");
        const auto saved = entries.empty() ? std::nullopt : manager.load_game(entries.front().id);
        expect(saved && test_support::same_state(saved->game.get_state(), thinking),
               "保存的是暂停时的局面");
        expect(saved && saved->opponent.search == ai::SearchKind::Graph &&
                   saved->opponent.graph.max_nodes == 31 && !saved->opponent.endgame_enabled(),
               "后台选步时存档也保留自定义参数");
    } else {
        expect(entries.empty(), "取消保存不产生存档");
    }
    expect(test_support::wait_until([&] { return history->count() == 1; }, 3000,
                                    "关闭保存对话框后电脑完成回合"),
           accept ? "确认保存后恢复排队动作" : "取消保存后恢复排队动作");
}

void check_compact_dialog() {
    QWidget owner;
    owner.resize(620, 410);
    owner.show();
    gui::HelpDialog help(&owner);
    QTimer::singleShot(0, &help, [&] {
        auto* close = find_button(help, QStringLiteral("关闭"));
        expect(help.width() <= owner.width() && help.height() <= owner.height() && close &&
                   help.rect().contains(close->mapTo(&help, close->rect().bottomRight())),
               "小窗口中帮助内容可滚动，关闭按钮在可见范围内");
        auto* shade = owner.findChild<QWidget*>(QStringLiteral("dialogShade"));
        owner.resize(820, 600);
        expect(shade && shade->geometry() == owner.rect(), "模态期间遮罩跟随主窗口缩放");
        help.reject();
    });
    help.exec();
    expect(!owner.findChild<QWidget*>(QStringLiteral("dialogShade")), "关闭弹窗后移除遮罩");
}

void check_help() {
    const test_support::TestDirectory sandbox;
    gui::MainWindow window;
    window.show();
    window.activateWindow();
    QApplication::processEvents();
    auto* menu = window.findChild<gui::MenuWidget*>();
    auto* setup = window.findChild<gui::SetupWidget*>();
    auto* game = window.findChild<gui::GameWidget*>();
    if (!menu || !setup || !game) {
        expect(false, "帮助用例找到三个页面");
        return;
    }
    auto* start = find_button(*menu, QStringLiteral("开始新游戏"));
    auto* random = setup->findChild<QPushButton*>(QStringLiteral("random"));
    auto* play = find_button(*setup, QStringLiteral("按默认布阵开局"));
    auto* help = find_button(*game, QStringLiteral("帮助"));
    auto* history = game->findChild<QListWidget*>(QStringLiteral("historyList"));
    if (!start || !random || !play || !help || !history) {
        expect(false, "可以从主页开局并在对局页查帮助");
        return;
    }

    start->click();
    random->click();
    bool opened = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        opened = true;
        auto* pages = dialog->findChild<QStackedWidget*>();
        auto* rules = find_button(*dialog, QStringLiteral("走棋规则"));
        expect(pages && has_label(*pages->currentWidget(), QStringLiteral("补齐剩余")),
               "布阵时按 F1 直接看摆棋方法");
        if (rules) {
            rules->click();
        }
        expect(pages && has_label(*pages->currentWidget(), QStringLiteral("吃子")),
               "切换到走棋示例");
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(dialog, &escape);
    });
    QKeyEvent f1(QEvent::KeyPress, Qt::Key_F1, Qt::NoModifier);
    QApplication::sendEvent(setup, &f1);
    expect(opened && setup->isVisible() && random->isChecked(), "Esc 只关帮助，布阵页保留选择");
    if (!opened) {
        return;
    }

    play->click();
    expect(test_support::wait_until([&] { return game->isVisible(); }, 5000, "进入走棋页"),
           "对手准备好后进入对局");
    game->set_action_delays(1, 1, 100);
    game->load_game_state(make_ai_thinking_state(), ai::PlayerConfig{ai::SearchKind::Random}, {});
    opened = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        opened = true;
        auto* pages = dialog->findChild<QStackedWidget*>();
        expect(pages && has_label(*pages->currentWidget(), QStringLiteral("吃子")),
               "对局中默认显示走棋示例");
        expect(test_support::expect_remains_false([&] { return history->count() != 0; }, 300,
                                                  "查帮助期间电脑走子"),
               "查帮助期间棋盘暂停");
        dialog->reject();
    });
    help->click();
    expect(opened && game->isVisible(), "关闭帮助后回到原对局");
    expect(test_support::wait_until([&] { return history->count() == 1; }, 3000, "电脑落子"),
           "关闭帮助后电脑完成之前的回合");
}

void check_weight_prompt() {
    const test_support::TestDirectory sandbox;
    ai::PlayerConfig config;
    config.use_endgame_table = false;
    config.eval = ai::EvalKind::Ntuple;
    config.weights_path = "原权重.bin";
    storage::SaveManager manager(storage::kDefaultDbPath);
    const auto state = make_ai_thinking_state();
    const auto id = manager.save_snapshot("自选权重", {state, {42, 0}}, config);
    ai::detail::NtupleWeights{}.save("替代权重.bin");
    gui::MainWindow window;
    window.show();
    auto* load = find_button(window, QStringLiteral("读取存档"));
    auto* page = window.findChild<gui::GameWidget*>();
    if (!load || !page) {
        expect(false, "读档权重用例找到入口和对局页");
        return;
    }
    const auto resume = [&](bool change) {
        bool prompted = false;
        QObject context;
        QTimer::singleShot(0, &context, [&] {
            auto* dialog = qobject_cast<gui::SaveLoadDialog*>(QApplication::activeModalWidget());
            if (dialog) {
                dialog->accept();
            }
            QTimer::singleShot(0, &context, [&] {
                auto* prompt = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!prompt) {
                    return;
                }
                auto* input = prompt->findChild<QLineEdit*>();
                auto* apply = find_button(*prompt, QStringLiteral("使用文件"));
                prompted = input && input->text() == QStringLiteral("原权重.bin") && apply;
                if (prompted && change) {
                    input->setText(QStringLiteral("替代权重.bin"));
                    apply->click();
                } else {
                    prompt->reject();
                }
            });
        });
        load->click();
        expect(prompted, "先显示存档指定的路径，确认后才打开权重");
    };
    resume(false);
    expect(!page->isVisible() && load->isVisible(), "取消使用权重时留在主页");
    resume(true);
    const auto original = manager.load_game(id);
    expect(test_support::wait_until([&] { return page->isVisible(); }, 5000, "使用替代权重") &&
               original && original->opponent.weights_path == config.weights_path,
           "更换权重后可续玩，未另行保存时原档不变");
}

void check_restore_history() {
    const test_support::TestDirectory sandbox;
    auto state = test_support::make_thinking_state(core::Side::Red, 1);
    test_support::put_piece(state, {0, 0}, core::Side::Red, 1);
    test_support::put_piece(state, {0, 1}, core::Side::Red, 2);
    test_support::put_piece(state, {4, 4}, core::Side::Blue, 1);
    auto game = core::Game::replay({state, {42, 0}});
    game.make_move({0, 0}, {0, 1});
    game.roll_dice();
    game.make_move({4, 4}, {3, 4});
    game.roll_dice();
    storage::SaveManager manager(storage::kDefaultDbPath);
    expect(
        manager.try_create_save("已走两手", game, ai::PlayerConfig{ai::SearchKind::Random}).created,
        "写入带历史的对局");

    gui::MainWindow window;
    window.show();
    auto* load = find_button(window, QStringLiteral("读取存档"));
    auto* page = window.findChild<gui::GameWidget*>();
    auto* history = window.findChild<QListWidget*>(QStringLiteral("historyList"));
    auto* board = page ? page->findChild<gui::BoardWidget*>() : nullptr;
    if (!load || !page || !history || !board) {
        expect(false, "可以从主页读档并查看棋盘和记录");
        return;
    }
    int sounds = 0;
    QObject::connect(page, &gui::GameWidget::piece_moved, &window, [&] { ++sounds; });
    QTimer::singleShot(0, &window, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (dialog) {
            auto* read = find_button(*dialog, QStringLiteral("读取"));
            if (read && read->isEnabled()) {
                read->click();
            } else {
                dialog->reject();
            }
        }
    });
    load->click();
    expect(test_support::wait_until([&] { return page->isVisible(); }, 5000, "载入历史") &&
               history->count() == 2 && sounds == 0,
           "读档后显示双方各一手，旧记录不触发落子音效");
    if (history->count() != 2) {
        return;
    }
    expect(history->item(0)->text().contains(QStringLiteral("你 R1 (0,0)→(0,1) 吃 R2")) &&
               history->item(0)->toolTip() == QStringLiteral("骰点 1") &&
               history->item(1)->text().contains(QStringLiteral("电脑 B1 (4,4)→(3,4)")),
           "恢复自吃、骰点和电脑走法");
    board->cell_clicked({0, 1});
    board->cell_clicked({1, 1});
    expect(history->count() == 3 && history->item(2)->text().startsWith(QStringLiteral("03")) &&
               sounds == 1,
           "沿用已掷骰点接着走第三手，只播放一次落子音效");
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    test_support::apply_gui_theme(app);

    check_restore_history();
    check_weight_prompt();
    check_save_pause(false);
    check_save_pause(true);
    check_help();
    check_compact_dialog();
    return test_support::finish();
}
