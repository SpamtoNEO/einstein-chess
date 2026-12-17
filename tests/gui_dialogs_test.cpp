/// @file tests/gui_dialogs_test.cpp
/// @brief GUI 对话框回归：直接构造对话框、操作控件并调用私有槽。
///
/// 大部分路径不进入模态事件循环，因此可在 offscreen 平台稳定运行。覆盖布阵
/// 对话框的默认编号、点击循环、换边清空与合法确认；存档对话框的列表读取、
/// 默认选中、名称 trim 与确认路径；同名覆盖确认；以及保存期间暂停 AI 定时器、
/// 确认或取消后按剩余时间恢复。
///
/// 注意：重复编号与空名称会弹出模态 QMessageBox，本用例刻意不触发这些分支，
/// 避免测试进程卡在无人关闭的对话框上；同名覆盖确认与保存暂停用 QTimer 自动操作。

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QRadioButton>
#include <QString>
#include <QTimer>
#include <QWidget>
#include <array>
#include <stdexcept>
#include <string>

#include "ai/ai.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/types.h"
#include "dialogs/save_load_dialog.h"
#include "dialogs/setup_dialog.h"
#include "gui_fixture.h"
#include "qt_wait.h"
#include "storage/save_manager.h"
#include "storage/sqlite_wrapper.h"
#include "test_directory.h"
#include "test_support.h"
#include "views/game_widget.h"

using test_support::expect;
using test_support::find_button;
using test_support::has_label;
using test_support::make_ai_thinking_state;

namespace {

/// @brief 取网格布局中 (x,y) 位置的按钮；越界或类型不符返回 nullptr。
QPushButton* grid_button_at(QGridLayout* grid, int x, int y) {
    if (grid == nullptr) {
        return nullptr;
    }
    QLayoutItem* item = grid->itemAtPosition(x, y);
    if (item == nullptr) {
        return nullptr;
    }
    return qobject_cast<QPushButton*>(item->widget());
}

/// @brief 按文本查找单选按钮，避免依赖控件创建顺序。
QRadioButton* find_radio(QWidget& root, const QString& needle) {
    for (QRadioButton* radio : root.findChildren<QRadioButton*>()) {
        if (radio->text().contains(needle)) {
            return radio;
        }
    }
    return nullptr;
}

/// @brief 下一个模态 QMessageBox 出现时点击指定标准按钮，避免测试卡在 exec()。
void click_next_message_box(QMessageBox::StandardButton button) {
    QTimer::singleShot(0, [button]() {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (box == nullptr) {
            return;
        }
        QAbstractButton* target = box->button(button);
        if (target != nullptr) {
            target->click();
        }
    });
}

/// @brief 保存对话框进入嵌套事件循环后，观察电脑是否暂停，再确认或取消。
void check_save_pause(bool accept) {
    gui::GameWidget widget;
    constexpr int delay_ms = 100;
    widget.set_action_delays(1, delay_ms, delay_ms);
    widget.resize(900, 700);
    widget.show();
    auto* history = widget.findChild<QListWidget*>();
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
        auto* confirm = find_button(*dialog, QStringLiteral("确认"));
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

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    const test_support::TestDirectory sandbox;

    // 布阵对话框：红方默认、编号 1~6 按区域顺序铺满、默认档位为 kDefaultLevel。
    {
        gui::SetupDialog dialog;
        expect(dialog.get_selected_side() == 1, "布阵默认红方");
        expect(dialog.get_opponent().level() == ai::kDefaultLevel, "布阵默认档位为默认档");

        const std::array<int, 6> expected{1, 2, 3, 4, 5, 6};
        expect(dialog.get_layout() == expected, "布阵按区域顺序填 1~6");

        QGridLayout* grid = dialog.findChild<QGridLayout*>();
        expect(grid != nullptr, "布阵对话框有网格布局");
        QPushButton* red_first = grid_button_at(grid, 0, 0);
        QPushButton* red_last = grid_button_at(grid, 2, 0);
        QPushButton* inactive = grid_button_at(grid, 2, 2);
        expect(red_first != nullptr && red_first->text() == "1", "红方 (0,0) 显示编号 1");
        expect(red_last != nullptr && red_last->text() == "6", "红方 (2,0) 显示编号 6");
        expect(inactive != nullptr && !inactive->isEnabled() && inactive->text().isEmpty(),
               "非活动格禁用且为空");
    }

    // 点击活动格只让该格在 1~6 循环；点击非活动格被忽略。
    {
        gui::SetupDialog dialog;
        QGridLayout* grid = dialog.findChild<QGridLayout*>();
        expect(QMetaObject::invokeMethod(&dialog, "on_grid_clicked", Q_ARG(int, 0), Q_ARG(int, 0)),
               "布阵点击槽可调用");

        const std::array<int, 6> after_first{2, 2, 3, 4, 5, 6};
        expect(dialog.get_layout() == after_first, "点击后编号 1 循环到 2");

        QPushButton* button = grid_button_at(grid, 0, 0);
        expect(button != nullptr && button->text() == "2", "被点击的按钮显示新编号");

        const std::array<int, 6> before_inactive = dialog.get_layout();
        expect(QMetaObject::invokeMethod(&dialog, "on_grid_clicked", Q_ARG(int, 2), Q_ARG(int, 2)),
               "非活动格槽可调用");
        expect(dialog.get_layout() == before_inactive, "活动区外的点击被忽略");
    }

    // 换到蓝方：旧编号清空，蓝方区域重新铺 1~6，红方按钮全部禁用。
    {
        gui::SetupDialog dialog;
        QRadioButton* blue = find_radio(dialog, QString::fromUtf8("蓝方"));
        expect(blue != nullptr, "布阵对话框有蓝方单选");
        if (blue != nullptr) {
            blue->setChecked(true);
        }

        expect(dialog.get_selected_side() == 2, "切换到蓝方");
        const std::array<int, 6> expected{1, 2, 3, 4, 5, 6};
        expect(dialog.get_layout() == expected, "换方后编号重置");

        QGridLayout* grid = dialog.findChild<QGridLayout*>();
        QPushButton* blue_first = grid_button_at(grid, 4, 4);
        QPushButton* red_cell = grid_button_at(grid, 0, 0);
        expect(blue_first != nullptr && blue_first->text() == "1", "蓝方 (4,4) 显示编号 1");
        expect(red_cell != nullptr && !red_cell->isEnabled(), "红方区域被禁用");

        expect(QMetaObject::invokeMethod(&dialog, "on_grid_clicked", Q_ARG(int, 4), Q_ARG(int, 4)),
               "蓝方网格点击槽可调用");
        expect(dialog.get_layout()[0] == 2, "蓝方点击后编号 1 循环到 2");
    }

    // 合法编号确认后对话框返回 Accepted。
    {
        gui::SetupDialog dialog;
        expect(QMetaObject::invokeMethod(&dialog, "on_confirm_clicked"), "布阵确认槽可调用");
        expect(dialog.result() == QDialog::Accepted, "合法布阵被接受");
    }

    // 存档对话框：空库提示、无选中项。
    {
        gui::SaveLoadDialog dialog(gui::DialogMode::Load);
        QListWidget* list = dialog.findChild<QListWidget*>();
        expect(list != nullptr && list->count() == 0, "读档对话框初始列表为空");
        expect(!dialog.get_selected_name().has_value(), "空库时没有选中项");
        bool save_name_threw = false;
        try {
            [[maybe_unused]] const auto& ignored = dialog.get_save_name();
        } catch (const std::logic_error&) {
            save_name_threw = true;
        }
        expect(save_name_threw, "读档模式调用 get_save_name 违反契约");
        expect(has_label(dialog, QString::fromUtf8("没有任何存档")), "读档对话框提示空库");
    }

    // 预置一个存档后，读取模式应选中最近一条，确认后返回 Accepted。
    {
        storage::SaveManager manager(storage::kDefaultDbPath);
        manager.save_game("alpha", make_ai_thinking_state(), ai::Level::Search, core::RngState{});
    }
    {
        gui::SaveLoadDialog dialog(gui::DialogMode::Load);
        QListWidget* list = dialog.findChild<QListWidget*>();
        expect(list != nullptr && list->count() == 1, "读档对话框列出存档");
        expect(list != nullptr && list->currentRow() == 0, "默认选中第一条");
        const auto selected = dialog.get_selected_name();
        expect(selected && *selected == "alpha", "返回选中的槽位名");

        expect(QMetaObject::invokeMethod(&dialog, "on_confirm_clicked"), "读档确认槽可调用");
        expect(dialog.result() == QDialog::Accepted, "读档接受选中槽位");
    }

    // 保存模式：列表可见、名称 trim 后返回、确认返回 Accepted。
    {
        gui::SaveLoadDialog dialog(gui::DialogMode::Save);
        QListWidget* list = dialog.findChild<QListWidget*>();
        QLineEdit* input = dialog.findChild<QLineEdit*>();
        expect(list != nullptr && list->count() == 1, "保存对话框列出现有槽位");
        expect(input != nullptr, "保存对话框有名称输入框");
        expect(has_label(dialog, QString::fromUtf8("同名将覆盖")), "保存对话框提示同名覆盖");

        if (input != nullptr) {
            input->setText("  my slot  ");
        }
        expect(dialog.get_save_name() == "my slot", "槽位名去掉首尾空白");

        expect(QMetaObject::invokeMethod(&dialog, "on_confirm_clicked"), "保存确认槽可调用");
        expect(dialog.result() == QDialog::Accepted, "保存接受非空名称");
    }

    // 同名保存必须二次确认：选 No 保持对话框，选 Yes 才接受。
    {
        gui::SaveLoadDialog dialog(gui::DialogMode::Save);
        QLineEdit* input = dialog.findChild<QLineEdit*>();
        expect(input != nullptr, "覆盖用例有名称输入框");
        if (input != nullptr) {
            input->setText("alpha");
        }
        click_next_message_box(QMessageBox::No);
        expect(QMetaObject::invokeMethod(&dialog, "on_confirm_clicked"), "覆盖确认槽可调用");
        expect(dialog.result() != QDialog::Accepted, "拒绝覆盖后对话框不关闭");
    }
    {
        gui::SaveLoadDialog dialog(gui::DialogMode::Save);
        QLineEdit* input = dialog.findChild<QLineEdit*>();
        expect(input != nullptr, "覆盖接受用例有名称输入框");
        if (input != nullptr) {
            input->setText("alpha");
        }
        click_next_message_box(QMessageBox::Yes);
        expect(QMetaObject::invokeMethod(&dialog, "on_confirm_clicked"), "覆盖接受槽可调用");
        expect(dialog.result() == QDialog::Accepted, "确认覆盖后接受对话框");
    }

    // 先取消，确认没有写入，再验证同一名称的正常保存。
    check_save_pause(false);
    check_save_pause(true);

    // 构造即开库：坏 schema 必须把异常抛给调用方，而不是在对话框内部吞掉。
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

    return test_support::finish();
}
