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
#include <QPushButton>
#include <QStackedWidget>
#include <QString>
#include <QTimer>
#include <QWidget>
#include <stdexcept>
#include <string>

#include "ai/ai.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/types.h"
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

/// @brief 触发模态提示。省略按钮名时按回车，验证实际的默认操作。
void check_prompt(QPushButton& trigger, const QString& expected_text, const QString& reply = {}) {
    bool opened = false;
    QObject context;
    QTimer::singleShot(0, &context, [&]() {
        auto* prompt = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!prompt || prompt == trigger.window()) {
            return;
        }
        expect(!qobject_cast<QMessageBox*>(prompt), "提示使用游戏内卡片");
        for (auto* label : prompt->findChildren<QLabel*>()) {
            if (label->text().remove('\n').contains(expected_text)) {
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

/// @brief 保存对话框进入嵌套事件循环后，观察电脑是否暂停，再确认或取消。
void check_save_pause(bool accept) {
    const test_support::TestDirectory sandbox;
    gui::GameWidget widget;
    constexpr int delay_ms = 100;
    widget.set_action_delays(1, delay_ms, delay_ms);
    widget.resize(900, 700);
    widget.show();
    auto* history = widget.findChild<QListWidget*>("historyList");
    auto* save = find_button(widget, QStringLiteral("保存"));
    expect(history && save, "保存暂停用例找到历史列表和保存按钮");
    if (!history || !save) {
        return;
    }
    const auto thinking = make_ai_thinking_state();
    ai::PlayerConfig config{ai::SearchKind::Graph};
    config.graph.max_nodes = 31;
    config.use_endgame_table = false;
    widget.load_game_state(thinking, ai::Opponent(config), core::RngState{});

    bool opened = false;
    QTimer::singleShot(0, &widget, [&] {
        auto* dialog = qobject_cast<gui::SaveLoadDialog*>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        opened = true;
        expect(test_support::expect_remains_false([&] { return history->count() != 0; },
                                                  delay_ms * 3, "保存期间电脑走子"),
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
    const auto saved = storage::SaveManager(storage::kDefaultDbPath).load_game("paused");
    if (accept) {
        expect(saved && test_support::same_state(saved->state, thinking), "保存的是暂停时的局面");
        expect(saved && !saved->opponent.level() &&
                   saved->opponent.config().search == ai::SearchKind::Graph &&
                   saved->opponent.config().graph.max_nodes == 31 &&
                   !saved->opponent.config().endgame_enabled(),
               "后台选步时存档也保留自定义参数");
    } else {
        expect(!saved, "取消保存不产生存档");
    }
    expect(test_support::wait_until([&] { return history->count() == 1; }, 3000,
                                    "关闭保存对话框后电脑完成回合"),
           accept ? "确认保存后恢复排队动作" : "取消保存后恢复排队动作");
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
    auto* start = find_button(*menu, "开始新游戏");
    auto* random = setup->findChild<QPushButton*>("random");
    auto* play = find_button(*setup, "按默认布阵开局");
    auto* help = find_button(*game, "帮助");
    auto* history = game->findChild<QListWidget*>("historyList");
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
        auto* rules = find_button(*dialog, "走棋规则");
        expect(pages && has_label(*pages->currentWidget(), "补齐剩余"),
               "布阵时按 F1 直接看摆棋方法");
        if (rules) {
            rules->click();
        }
        expect(pages && has_label(*pages->currentWidget(), "吃子"), "切换到走棋示例");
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
    game->set_action_delays(1, 1, 100);
    game->load_game_state(make_ai_thinking_state(), ai::Level::Random, {});
    opened = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        opened = true;
        auto* pages = dialog->findChild<QStackedWidget*>();
        expect(pages && has_label(*pages->currentWidget(), "吃子"), "对局中默认显示走棋示例");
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
    gui::SaveLoadDialog dialog(gui::DialogMode::Load);
    QListWidget* list = dialog.findChild<QListWidget*>();
    expect(list != nullptr && list->count() == 0, "读档对话框初始列表为空");
    expect(!dialog.get_selected_name().has_value(), "空库时没有选中项");
    auto* read = find_button(dialog, "读取");
    expect(read && !read->isEnabled(), "空库时不能读取");
    bool save_name_threw = false;
    try {
        [[maybe_unused]] const auto& ignored = dialog.get_save_name();
    } catch (const std::logic_error&) {
        save_name_threw = true;
    }
    expect(save_name_threw, "读档模式调用 get_save_name 违反契约");
    expect(has_label(dialog, QString::fromUtf8("没有任何存档")), "读档对话框提示空库");
}

void save_sample_game() {
    storage::SaveManager manager(storage::kDefaultDbPath);
    manager.save_game("alpha", make_ai_thinking_state(), ai::Level::Search, core::RngState{});
}

void check_recent_save() {
    const test_support::TestDirectory sandbox;
    save_sample_game();
    gui::SaveLoadDialog dialog(gui::DialogMode::Load);
    QListWidget* list = dialog.findChild<QListWidget*>();
    expect(list != nullptr && list->count() == 1, "读档对话框列出存档");
    expect(list != nullptr && list->currentRow() == 0, "默认选中第一条");
    const auto selected = dialog.get_selected_name();
    expect(selected && *selected == "alpha", "返回选中的槽位名");

    expect(QMetaObject::invokeMethod(&dialog, "on_confirm_clicked"), "读档确认槽可调用");
    expect(dialog.result() == QDialog::Accepted, "读档接受选中槽位");
}

void check_save_name() {
    const test_support::TestDirectory sandbox;
    save_sample_game();
    gui::SaveLoadDialog dialog(gui::DialogMode::Save);
    QListWidget* list = dialog.findChild<QListWidget*>();
    QLineEdit* input = dialog.findChild<QLineEdit*>();
    expect(list != nullptr && list->count() == 1, "保存对话框列出现有槽位");
    expect(input != nullptr, "保存对话框有名称输入框");
    auto* save = find_button(dialog, "保存");
    expect(save && !save->isEnabled(), "空名称不能确认保存");
    if (list && list->count() && input) {
        list->itemClicked(list->item(0));
        expect(input->text() == "alpha" && save && save->isEnabled(), "点已有记录回填名称");
    }
    expect(has_label(dialog, QString::fromUtf8("同名将覆盖")), "保存对话框提示同名覆盖");

    if (input != nullptr) {
        input->setText("  my slot  ");
    }
    expect(dialog.get_save_name() == "my slot", "槽位名去掉首尾空白");

    expect(QMetaObject::invokeMethod(&dialog, "on_confirm_clicked"), "保存确认槽可调用");
    expect(dialog.result() == QDialog::Accepted, "保存接受非空名称");
}

void check_overwrite_confirmation() {
    const test_support::TestDirectory sandbox;
    // 连续回车不能误覆盖，取消后可以在原窗口继续编辑。
    const QString name(60, QLatin1Char('W'));
    storage::SaveManager manager(storage::kDefaultDbPath);
    manager.save_game(name.toStdString(), make_ai_thinking_state(), ai::Level::Random,
                      core::RngState{});
    gui::SaveLoadDialog dialog(gui::DialogMode::Save);
    dialog.show();
    auto* input = dialog.findChild<QLineEdit*>();
    auto* save = find_button(dialog, "保存");
    expect(input && save, "覆盖用例有名称输入框和保存按钮");
    if (input && save) {
        input->setText(name);
        check_prompt(*save, "覆盖存档");
        expect(dialog.isVisible() && input->text() == name, "默认回车不覆盖，保留输入");
        check_prompt(*save, name, "取消");
        expect(dialog.isVisible() && input->text() == name, "取消覆盖后仍可编辑");
        check_prompt(*save, "覆盖存档", "覆盖");
        expect(dialog.result() == QDialog::Accepted, "明确同意覆盖后接受存档");
    }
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
        gui::SaveLoadDialog dialog(gui::DialogMode::Load);
    } catch (const std::runtime_error&) {
        constructor_threw = true;
    }
    expect(constructor_threw, "保存对话框向上抛出 schema 错误");

    gui::MainWindow window;
    window.show();
    auto* load = find_button(window, "读取存档");
    expect(load != nullptr, "主页有读取按钮");
    if (load) {
        check_prompt(*load, "读取失败", "确定");
        expect(load->isVisible() && load->isEnabled(), "关闭读档错误提示后仍可操作主页");
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);

    check_empty_database();
    check_recent_save();
    check_save_name();
    check_overwrite_confirmation();
    check_save_pause(false);
    check_save_pause(true);
    check_help();
    check_broken_database();
    return test_support::finish();
}
