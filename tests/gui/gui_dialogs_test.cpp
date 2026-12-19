/// @file tests/gui/gui_dialogs_test.cpp
/// @brief 存读档、游戏帮助与模态期间的电脑回合暂停。

#include <QApplication>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
#include <QString>
#include <QTimer>
#include <QWidget>
#include <cstdint>
#include <stdexcept>
#include <string>

#include "ai/ai.h"
#include "ai/ntuple.h"
#include "components/board_widget.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "dialogs/help_dialog.h"
#include "dialogs/save_load_dialog.h"
#include "gui_fixture.h"
#include "main_window.h"
#include "qt_wait.h"
#include "storage/save_manager.h"
#include "storage/sqlite_wrapper.h"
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

// 省略按钮名时按回车，验证提示框的默认操作。
void check_prompt(QPushButton& trigger, const QString& expected_text, const QString& reply = {}) {
    bool opened = false;
    QObject context;
    QTimer::singleShot(0, &context, [&]() {
        auto* prompt = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!prompt || prompt == trigger.window()) {
            return;
        }
        expect(!qobject_cast<QMessageBox*>(prompt), "提示使用游戏内卡片");
        if (auto* details = prompt->findChild<QPlainTextEdit*>()) {
            opened = details->isReadOnly() && details->toPlainText().contains(expected_text);
        }
        for (auto* label : prompt->findChildren<QLabel*>()) {
            if (label->text().remove(QLatin1Char('\n')).contains(expected_text)) {
                opened = true;
                expect(label->minimumSizeHint().width() <= label->width(),
                       "提示文字没有被水平截断");
            }
        }
        if (reply.isEmpty()) {
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(prompt, &enter);
        } else if (auto* button = find_button(*prompt, reply)) {
            button->click();
        }
        if (prompt->isVisible()) {
            expect(false, "提示卡片响应按钮或回车");
            prompt->reject();
        }
    });
    trigger.click();
    expect(opened, "游戏内卡片显示预期提示");
}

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

void check_empty_database() {
    const test_support::TestDirectory sandbox;
    // 存档对话框：空库提示、无选中项。
    gui::SaveLoadDialog dialog;
    auto* list = dialog.findChild<QListWidget*>();
    expect(list != nullptr && list->count() == 0, "读档对话框初始列表为空");
    expect(!dialog.selected_save().has_value(), "空库时没有选中项");
    auto* read = find_button(dialog, QStringLiteral("读取"));
    expect(read && !read->isEnabled(), "空库时不能读取");
    expect(has_label(dialog, QStringLiteral("没有任何存档")), "读档对话框提示空库");
}

std::int64_t save_sample_game() {
    storage::SaveManager manager(storage::kDefaultDbPath);
    return manager.save_snapshot("alpha", {make_ai_thinking_state(), {}},
                                 ai::level_preset(ai::Level::Search));
}

void check_recent_save() {
    const test_support::TestDirectory sandbox;
    const auto id = save_sample_game();
    gui::SaveLoadDialog dialog;
    auto* list = dialog.findChild<QListWidget*>();
    expect(list != nullptr && list->count() == 1, "读档对话框列出存档");
    expect(list != nullptr && list->currentRow() == 0, "默认选中第一条");
    const auto selected = dialog.selected_save();
    expect(selected && selected->id == id && selected->name == "alpha", "选中项含存档 ID 和原名");

    expect(QMetaObject::invokeMethod(&dialog, "on_confirm_clicked"), "读档确认槽可调用");
    expect(dialog.result() == QDialog::Accepted, "读档接受选中槽位");
}

void rename_selected(QPushButton& rename, const QString& original) {
    QTimer::singleShot(0, rename.window(), [&] {
        auto* prompt = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!prompt || prompt == rename.window()) {
            return;
        }
        auto* input = prompt->findChild<QLineEdit*>();
        auto* confirm = find_button(*prompt, QStringLiteral("确认改名"));
        if (!input || !confirm) {
            prompt->reject();
            return;
        }
        expect(input->text() == original && !confirm->isEnabled(),
               "改名前填入原名，未修改不能提交");
        input->setText(QStringLiteral("  新名称  "));
        confirm->click();
        if (prompt->isVisible()) {
            prompt->reject();
        }
    });
    rename.click();
}

void check_save_management() {
    const test_support::TestDirectory sandbox;
    const auto id = save_sample_game();
    gui::SaveLoadDialog dialog;
    dialog.show();
    auto* rename = find_button(dialog, QStringLiteral("重命名"));
    auto* remove = find_button(dialog, QStringLiteral("删除"));
    auto* read = find_button(dialog, QStringLiteral("读取"));
    if (!rename || !remove || !read) {
        expect(false, "读档页提供重命名、删除和读取");
        return;
    }
    rename_selected(*rename, QStringLiteral("alpha"));
    storage::SaveManager manager(storage::kDefaultDbPath);
    const auto renamed = dialog.selected_save();
    expect(renamed && renamed->name == "新名称" && renamed->id == id && manager.load_game(id),
           "改名后保持选中，新名称可用");
    check_prompt(*remove, QStringLiteral("删除存档"));
    const auto kept = dialog.selected_save();
    expect(kept && kept->id == id && manager.load_game(id), "回车默认取消删除");
    check_prompt(*remove, QStringLiteral("新名称"), QStringLiteral("删除"));
    expect(!dialog.selected_save() && manager.list_saves().empty() &&
               has_label(dialog, QStringLiteral("没有任何存档")),
           "确认后删除最后一条，列表显示空库");
    expect(!read->isEnabled() && !rename->isEnabled() && !remove->isEnabled(),
           "删空后无法继续操作原来的存档");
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

storage::SavedGame pending_game() {
    return {core::Game::replay({make_ai_thinking_state(), {22, 0}}), ai::level_preset()};
}

void check_save_name() {
    const test_support::TestDirectory sandbox;
    save_sample_game();
    gui::SaveLoadDialog dialog(pending_game());
    auto* list = dialog.findChild<QListWidget*>();
    auto* input = dialog.findChild<QLineEdit*>();
    expect(list != nullptr && list->count() == 1, "保存对话框列出现有槽位");
    expect(input != nullptr, "保存对话框有名称输入框");
    auto* save = find_button(dialog, QStringLiteral("保存"));
    expect(save && !save->isEnabled(), "空名称不能确认保存");
    if (list && list->count() && input) {
        list->setCurrentRow(0);
        expect(input->text() == QStringLiteral("alpha") && save && save->isEnabled(),
               "点已有记录回填名称");
    }
    expect(has_label(dialog, QStringLiteral("同名需确认覆盖")), "保存对话框提示同名覆盖");

    if (input != nullptr) {
        input->selectAll();
        input->insert(QStringLiteral("  my slot  "));
        expect(!dialog.selected_save() && input->text() == QStringLiteral("  my slot  "),
               "手动编辑取消原来选择，保留新输入");
    }
    expect(QMetaObject::invokeMethod(&dialog, "on_confirm_clicked"), "保存确认槽可调用");
    expect(dialog.result() == QDialog::Accepted, "保存接受非空名称");
    const auto entries = storage::SaveManager(storage::kDefaultDbPath).list_saves();
    expect(entries.size() == 2 && (entries[0].name == "my slot" || entries[1].name == "my slot"),
           "保存前去掉首尾空格，保留中间空格，原存档不变");
}

void check_selection() {
    const test_support::TestDirectory sandbox;
    save_sample_game();
    storage::SaveManager manager(storage::kDefaultDbPath);
    manager.save_snapshot("beta", {make_ai_thinking_state(), {}}, ai::level_preset());
    gui::SaveLoadDialog save(pending_game());
    auto* list = save.findChild<QListWidget*>();
    auto* input = save.findChild<QLineEdit*>();
    if (!list || list->count() != 2 || !input) {
        expect(false, "保存窗口列出两个存档");
        return;
    }
    save.show();
    list->setCurrentRow(0);
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QApplication::sendEvent(list, &down);
    expect(list->currentRow() == 1 && input->text() == list->item(1)->text(),
           "方向键切换存档同步回填名称");
    list->clearSelection();
    expect(!save.selected_save() && input->text().isEmpty(), "取消选择清除回填内容");

    gui::SaveLoadDialog load;
    list = load.findChild<QListWidget*>();
    if (!list) {
        expect(false, "读档窗口有存档列表");
        return;
    }
    list->clearSelection();
    expect(list->currentItem() && !load.selected_save() && !load.load_selected(),
           "保留焦点行但取消选择后没有操作目标");
    for (const auto& text :
         {QStringLiteral("读取"), QStringLiteral("重命名"), QStringLiteral("删除")}) {
        const auto* button = find_button(load, text);
        expect(button && !button->isEnabled(), "取消选择后禁用读档和管理按钮");
    }
}

void check_legacy_names() {
    const test_support::TestDirectory sandbox;
    storage::SaveManager manager(storage::kDefaultDbPath);
    const auto game = pending_game();
    const auto plain_id = manager.try_create_save("A", game.game, game.opponent).entry.id;
    const auto padded_id =
        manager.save_snapshot("old", {make_ai_thinking_state(), {11, 0}}, game.opponent);
    storage::Database db(std::string(storage::kDefaultDbPath));
    storage::Statement(db, "UPDATE saves SET name=' A ' WHERE name='old'").step();

    gui::SaveLoadDialog dialog(game);
    dialog.show();
    auto* list = dialog.findChild<QListWidget*>();
    auto* save = find_button(dialog, QStringLiteral("保存"));
    if (!list || !save || list->count() != 2) {
        expect(false, "旧库中首尾有无空格的两个名字都可见");
        return;
    }
    const auto old = list->findItems(QStringLiteral(" A "), Qt::MatchExactly);
    if (old.isEmpty()) {
        expect(false, "旧存档保留首尾空格");
        return;
    }
    list->setCurrentItem(old.front());
    check_prompt(*save, QStringLiteral("重命名"), QStringLiteral("确定"));
    const auto padded = manager.load_game(padded_id);
    const auto plain = manager.load_game(plain_id);
    expect(dialog.isVisible() && padded && plain && padded->game.seed() == 11 &&
               plain->game.seed() == 22,
           "点选首尾有空格的旧存档不会改写同名新档");
    manager.rename_save(padded_id, "旧局");
    manager.delete_save(padded_id);
    expect(manager.list_saves().size() == 1 && manager.load_game(plain_id),
           "旧名字可以精确改名和删除");
}

void check_invisible_prefix() {
    const test_support::TestDirectory sandbox;
    storage::SaveManager manager(storage::kDefaultDbPath);
    const auto game = pending_game();
    const auto state = make_ai_thinking_state();
    const auto plain = manager.save_snapshot("A", {state, {11, 0}}, game.opponent);
    const std::string original = u8"\uFEFFA";
    const auto marked = manager.save_snapshot(original, {state, {33, 0}}, game.opponent);
    const auto select_marked = [&](gui::SaveLoadDialog& dialog) {
        auto* list = dialog.findChild<QListWidget*>();
        if (!list || list->count() != 2) {
            return false;
        }
        const auto items = list->findItems(QStringLiteral("U+FEFF"), Qt::MatchContains);
        if (items.size() != 1) {
            return false;
        }
        list->setCurrentItem(items.front());
        const auto entry = dialog.selected_save();
        return entry && entry->id == marked && entry->name == original;
    };

    gui::SaveLoadDialog save(game);
    auto* input = save.findChild<QLineEdit*>();
    auto* confirm = find_button(save, QStringLiteral("保存"));
    if (!select_marked(save) || !input || !confirm) {
        expect(false, "保存列表明确标记不可见字符，保留原名和 ID");
        return;
    }
    expect(input->text().toStdString() == original, "编辑框保留首字符，不写入显示标记");
    check_prompt(*confirm, QStringLiteral("U+FEFF"), QStringLiteral("覆盖"));
    const auto overwritten = manager.load_game(marked);
    expect(overwritten && overwritten->game.seed() == 22, "覆盖选中 ID 的对局");

    gui::SaveLoadDialog load;
    auto* rename = find_button(load, QStringLiteral("重命名"));
    auto* remove = find_button(load, QStringLiteral("删除"));
    if (!select_marked(load) || !rename || !remove) {
        expect(false, "读档列表可定位到带不可见字符的存档");
        return;
    }
    const auto saved = load.load_selected();
    expect(saved && saved->game.seed() == 22, "读取选中 ID 的对局");
    rename_selected(*rename, QStringLiteral("\uFEFFA"));
    const auto renamed = load.selected_save();
    expect(renamed && renamed->name == "新名称" && renamed->id == marked, "改名后按 ID 定位原记录");
    check_prompt(*remove, QStringLiteral("新名称"), QStringLiteral("删除"));
    const auto kept = manager.load_game(plain);
    expect(kept && kept->game.seed() == 11 && !manager.load_game(marked),
           "同形名称的另一份存档在覆盖、改名和删除后保持不变");
}

void check_overwrite_confirmation() {
    const test_support::TestDirectory sandbox;
    // 连续回车不能误覆盖，取消后可以在原窗口继续编辑。
    const QString name(60, QLatin1Char('W'));
    storage::SaveManager manager(storage::kDefaultDbPath);
    manager.save_snapshot(name.toStdString(), {make_ai_thinking_state(), {}},
                          ai::PlayerConfig{ai::SearchKind::Random});
    gui::SaveLoadDialog dialog(pending_game());
    dialog.show();
    auto* input = dialog.findChild<QLineEdit*>();
    auto* save = find_button(dialog, QStringLiteral("保存"));
    auto* list = dialog.findChild<QListWidget*>();
    expect(list && list->count() == 1 && !list->horizontalScrollBar()->isVisible() &&
               list->item(0)->toolTip() == name,
           "长名称不挤出水平滚动条，悬停可见全名");
    expect(input && save, "覆盖用例有名称输入框和保存按钮");
    if (input && save) {
        input->setText(name);
        check_prompt(*save, QStringLiteral("覆盖存档"));
        expect(dialog.isVisible() && input->text() == name, "默认回车不覆盖，保留输入");
        check_prompt(*save, name, QStringLiteral("取消"));
        expect(dialog.isVisible() && input->text() == name, "取消覆盖后仍可编辑");
        check_prompt(*save, QStringLiteral("覆盖存档"), QStringLiteral("覆盖"));
        expect(dialog.result() == QDialog::Accepted, "明确同意覆盖后接受存档");
    }
}

void check_late_conflict() {
    const test_support::TestDirectory sandbox;
    gui::SaveLoadDialog dialog(pending_game());
    dialog.show();
    auto* input = dialog.findChild<QLineEdit*>();
    auto* save = find_button(dialog, QStringLiteral("保存"));
    if (!input || !save) {
        expect(false, "并发保存用例找到输入框和按钮");
        return;
    }

    // 弹窗已经读取了空列表，此时另一个连接才保存同名对局。
    storage::SaveManager other(storage::kDefaultDbPath);
    auto old = core::Game::replay({make_ai_thinking_state(), {11, 0}});
    const auto moves = core::rules::collect_legal_moves(old.get_state().rules_view());
    old.make_move(moves[0].from, moves[0].to);
    const auto id = other.try_create_save("slot", old, ai::level_preset()).entry.id;
    input->setText(QStringLiteral("　slot "));
    check_prompt(*save, QStringLiteral("覆盖存档"), QStringLiteral("取消"));
    const auto saved = other.load_game(id);
    expect(dialog.isVisible() && saved && saved->game.seed() == 11 &&
               saved->game.history().size() == 1,
           "取消覆盖保留弹窗、原种子和全部历史");
    if (dialog.isVisible()) {
        check_prompt(*save, QStringLiteral("覆盖存档"), QStringLiteral("覆盖"));
        const auto replaced = other.load_game(id);
        expect(dialog.result() == QDialog::Accepted && replaced && replaced->game.seed() == 22 &&
                   replaced->game.history().empty(),
               "明确确认后才覆盖弹窗打开后出现的同名存档");
    }
}

void check_replaced_during_confirmation() {
    const test_support::TestDirectory sandbox;
    const auto original = save_sample_game();
    storage::SaveManager other(storage::kDefaultDbPath);
    gui::SaveLoadDialog dialog(pending_game());
    dialog.show();
    auto* input = dialog.findChild<QLineEdit*>();
    auto* save = find_button(dialog, QStringLiteral("保存"));
    if (!input || !save) {
        expect(false, "可以输入重名存档并请求覆盖");
        return;
    }
    input->setText(QStringLiteral("alpha"));
    bool rejected = false;
    QTimer::singleShot(0, &dialog, [&] {
        auto* prompt = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!prompt || prompt == &dialog) {
            return;
        }
        auto* confirm = find_button(*prompt, QStringLiteral("覆盖"));
        if (!confirm) {
            prompt->reject();
            return;
        }
        other.delete_save(original);
        other.save_snapshot("alpha", {make_ai_thinking_state(), {33, 0}}, ai::level_preset());
        QTimer::singleShot(0, &dialog, [&] {
            auto* alert = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (alert && alert != &dialog) {
                rejected = has_label(*alert, QStringLiteral("原存档已不存在"));
                alert->accept();
            }
        });
        confirm->click();
    });
    save->click();
    const auto entries = other.list_saves();
    const auto kept = entries.empty() ? std::nullopt : other.load_game(entries.front().id);
    expect(rejected && dialog.isVisible() && input->text() == QStringLiteral("alpha"),
           "等待确认期间原存档消失，提示失败并保留输入");
    expect(entries.size() == 1 && kept && kept->game.seed() == 33,
           "确认不会误写另一窗口新建的同名存档");
}

void check_broken_database() {
    const test_support::TestDirectory sandbox;
    save_sample_game();
    {
        storage::Database db(std::string(storage::kDefaultDbPath));
        storage::Statement stmt(db, "ALTER TABLE saves RENAME COLUMN name TO invalid_name;");
        stmt.step();
    }
    bool constructor_threw = false;
    try {
        gui::SaveLoadDialog dialog;
    } catch (const std::runtime_error&) {
        constructor_threw = true;
    }
    expect(constructor_threw, "保存对话框向上抛出 schema 错误");

    gui::MainWindow window;
    window.show();
    auto* load = find_button(window, QStringLiteral("读取存档"));
    expect(load != nullptr, "主页有读取按钮");
    if (load) {
        check_prompt(*load, QStringLiteral("读取失败"), QStringLiteral("确定"));
        expect(load->isVisible() && load->isEnabled(), "关闭读档错误提示后仍可操作主页");
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    test_support::apply_gui_theme(app);

    check_empty_database();
    check_recent_save();
    check_save_management();
    check_restore_history();
    check_weight_prompt();
    check_save_name();
    check_selection();
    check_overwrite_confirmation();
    check_legacy_names();
    check_invisible_prefix();
    check_late_conflict();
    check_replaced_during_confirmation();
    check_save_pause(false);
    check_save_pause(true);
    check_help();
    check_compact_dialog();
    check_broken_database();
    return test_support::finish();
}
