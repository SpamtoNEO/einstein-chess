/// @file tests/gui/gui_save_dialog_test.cpp
/// @brief 存档对话框的选择、命名、覆盖确认和失败处理。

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
#include <QString>
#include <QTimer>
#include <QWidget>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

#include "ai/ai.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "dialogs/save_load_dialog.h"
#include "gui_fixture.h"
#include "main_window.h"
#include "storage/save_manager.h"
#include "storage/sqlite_wrapper.h"
#include "test_directory.h"
#include "test_support.h"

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
    check_save_name();
    check_selection();
    check_overwrite_confirmation();
    check_legacy_names();
    check_invisible_prefix();
    check_late_conflict();
    check_replaced_during_confirmation();
    check_broken_database();
    return test_support::finish();
}
