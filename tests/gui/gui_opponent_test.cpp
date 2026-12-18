/// @file tests/gui/gui_opponent_test.cpp
/// @brief 从布阵页选对手，检查预算联动、切换算法、权重校验与取消编辑。

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QTimer>
#include <stdexcept>

#include "ai/ntuple.h"
#include "dialogs/opponent_dialog.h"
#include "gui_fixture.h"
#include "test_directory.h"
#include "test_support.h"
#include "views/setup_widget.h"

using test_support::expect;

namespace {

template <typename T>
T* field(QWidget& dialog, const QString& name = {}) {
    auto* input = dialog.findChild<T*>(name);
    if (!input) {
        throw std::runtime_error("未找到控件 " + name.toStdString());
    }
    return input;
}

enum class TimeLimitReply { Cancel, Enable, Escape, Return };

void set_time_limit(QCheckBox& check, TimeLimitReply reply) {
    bool warned = false;
    QObject context;
    QTimer::singleShot(0, &context, [&]() {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        warned = !qobject_cast<QMessageBox*>(dialog) &&
                 test_support::has_label(*dialog, QStringLiteral("读档")) &&
                 test_support::has_label(*dialog, QStringLiteral("实际等待"));
        if (reply == TimeLimitReply::Escape || reply == TimeLimitReply::Return) {
            const auto key = reply == TimeLimitReply::Escape ? Qt::Key_Escape : Qt::Key_Return;
            QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
            QApplication::sendEvent(dialog, &press);
        } else {
            const auto text = reply == TimeLimitReply::Enable ? QStringLiteral("启用限时")
                                                              : QStringLiteral("取消");
            if (auto* button = test_support::find_button(*dialog, text)) {
                button->click();
            }
        }
        if (dialog->isVisible()) {
            expect(false, "限时确认框响应按钮和键盘操作");
            dialog->reject();
        }
    });
    check.click();
    expect(warned && check.isChecked() == (reply == TimeLimitReply::Enable),
           "限时使用游戏内卡片说明读档和等待时间，默认取消");
}

void check_budget() {
    gui::OpponentDialog dialog(ai::kDefaultLevel);
    dialog.show();
    auto* minimum = field<QLineEdit>(dialog, "minDepth");
    auto* depth = field<QLineEdit>(dialog, "maxDepth");
    auto* nodes = field<QLineEdit>(dialog, "nodeBudget");
    auto* timed = field<QCheckBox>(dialog, "timed");
    auto* ms = field<QLineEdit>(dialog, "timeBudget");
    auto* apply = test_support::find_button(dialog, "应用");
    expect(apply && !minimum->isVisible() && !ms->isEnabled(), "固定深度隐藏起始深度并禁用时限");
    if (!apply) {
        return;
    }
    depth->setText("0");
    apply->click();
    expect(dialog.isVisible() && test_support::has_label(dialog, "节点预算"),
           "拒绝没有终止条件的配置");
    nodes->setText("1000");
    expect(minimum->isVisible(), "只设置节点预算也会逐层加深");
    nodes->setText("0");
    set_time_limit(*timed, TimeLimitReply::Cancel);
    set_time_limit(*timed, TimeLimitReply::Escape);
    set_time_limit(*timed, TimeLimitReply::Return);
    expect(!ms->isEnabled() && !minimum->isVisible(), "取消限时恢复固定深度");
    set_time_limit(*timed, TimeLimitReply::Enable);
    expect(ms->isEnabled() && minimum->isVisible() && ms->selectedText() == ms->text() &&
               ms->text().toInt() == ai::kBotzoneConfig.expectiminimax.time_budget_ms,
           "启用限时后选中默认毫秒数，也可设置起始深度");
    ms->setText("420");
    minimum->setText("4");
    depth->setText("3");
    apply->click();
    expect(dialog.isVisible(), "拒绝高于最大深度的起始深度");
    depth->setText("0");
    nodes->setText("7500");
    apply->click();
    const auto& search = dialog.opponent().config().expectiminimax;
    expect(dialog.result() == QDialog::Accepted && search.min_depth == 4 && search.max_depth == 0 &&
               search.node_budget == 7500 && search.time_budget_ms == 420,
           "同时保留两项预算和起始深度");
}

void check_fields() {
    gui::OpponentDialog dialog(ai::Level::Search);
    dialog.show();
    auto* algorithm = field<QComboBox>(dialog, "algorithm");
    auto* evaluation = field<QComboBox>(dialog, "evaluation");
    auto* path = field<QLineEdit>(dialog, "weightsPath");
    auto* exploration = field<QLineEdit>(dialog, "exploration");
    auto* apply = test_support::find_button(dialog, "应用");
    expect(apply != nullptr, "自定义对话框有应用按钮");
    if (!apply) {
        return;
    }
    field<QLineEdit>(dialog, "nodeBudget")->setText("3500");
    algorithm->setCurrentIndex(algorithm->findData(static_cast<int>(ai::SearchKind::Mcts)));
    expect(exploration->isVisible() && !field<QLineEdit>(dialog, "minDepth")->isVisible(),
           "MCTS 隐藏期望搜索的预算");
    exploration->setText("0");
    apply->click();
    expect(dialog.isVisible(), "拒绝非正探索系数");
    exploration->setText("0.75");
    evaluation->setCurrentIndex(evaluation->findData(static_cast<int>(ai::EvalKind::Ntuple)));
    path->setText(QStringLiteral("自定义 权重.bin"));
    apply->click();
    expect(dialog.isVisible() && test_support::has_label(dialog, "无法打开"),
           "权重缺失时可留在原处修正");
    ai::detail::NtupleWeights{}.save(path->text().toStdString());
    field<QCheckBox>(dialog, "useEndgame")->setChecked(false);
    apply->click();
    const auto& config = dialog.opponent().config();
    expect(dialog.result() == QDialog::Accepted && config.search == ai::SearchKind::Mcts &&
               config.mcts.exploration == 0.75 && !config.expectiminimax.has_budget() &&
               config.weights_path == QFileInfo(path->text()).absoluteFilePath().toStdString() &&
               !config.endgame_enabled(),
           "恢复有效路径后应用，隐藏的预算不会带入 MCTS");

    gui::OpponentDialog again(dialog.opponent());
    again.show();
    algorithm = field<QComboBox>(again, "algorithm");
    algorithm->setCurrentIndex(algorithm->findData(static_cast<int>(ai::SearchKind::Defense)));
    expect(!field<QComboBox>(again, "evaluation")->isVisible() &&
               !field<QLineEdit>(again, "weightsPath")->isVisible() &&
               !field<QCheckBox>(again, "useEndgame")->isVisible(),
           "防守档不显示搜索和评估参数");
    test_support::find_button(again, "应用")->click();
    const auto& defense = again.opponent().config();
    expect(defense.search == ai::SearchKind::Defense && defense.weights_path.empty() &&
               defense.eval == ai::EvalKind::Race,
           "切换到基线算法会丢弃隐藏的权重");
}

void check_setup() {
    gui::SetupWidget setup;
    setup.show();
    auto* menu = field<QComboBox>(setup, "opponentPreset");
    auto* edit = field<QPushButton>(setup, "editOpponent");
    auto* hint = field<QLabel>(setup, "opponentHint");
    auto* board = field<gui::SetupBoard>(setup);
    board->fill_default();
    const auto layout = board->pieces();
    expect(setup.get_opponent().level() == ai::kDefaultLevel, "开局选中默认对手");
    for (const auto& preset : ai::kLevelPresets) {
        menu->setCurrentIndex(menu->findData(static_cast<int>(preset.level)));
        expect(menu->currentText().contains(QString::fromUtf8(preset.name)) &&
                   hint->text() == QString::fromStdString(preset.description()) &&
                   setup.get_opponent().level() == preset.level,
               "切换预设时对手名称、说明和实际算法一致");
    }
    const int graph = menu->findData(static_cast<int>(ai::Level::Graph));
    const int custom = menu->count() - 1;
    menu->setCurrentIndex(graph);
    const auto cancel = []() {
        qobject_cast<QDialog*>(QApplication::activeModalWidget())->reject();
    };
    QTimer::singleShot(0, &setup, cancel);
    menu->setCurrentIndex(custom);
    expect(menu->currentIndex() == graph && !edit->isVisible(), "首次取消恢复先前的预设");

    QTimer::singleShot(0, &setup, []() {
        auto* dialog = qobject_cast<gui::OpponentDialog*>(QApplication::activeModalWidget());
        auto* nodes = field<QLineEdit>(*dialog, "graphNodes");
        expect(nodes->isVisible(), "从图搜索预设进入自定义时沿用原算法");
        nodes->setText("2000001");
        auto* apply = test_support::find_button(*dialog, "应用");
        apply->click();
        expect(dialog->isVisible(), "图预算超限不能应用");
        nodes->setText("321");
        apply->click();
    });
    menu->setCurrentIndex(custom);
    expect(edit->isVisible() && !setup.get_opponent().level() && hint->text().contains("321"),
           "应用自定义后布阵页展示当前参数并允许再次编辑");
    QTimer::singleShot(0, &setup, cancel);
    edit->click();
    menu->setCurrentIndex(graph);
    expect(setup.get_opponent().level() == ai::Level::Graph && !edit->isVisible() &&
               !hint->text().contains("321"),
           "切回预设后移除自定义参数");
    menu->setCurrentIndex(custom);
    const auto choice = setup.get_opponent();
    expect(choice.config().graph.max_nodes == 321 && layout == board->pieces(),
           "取消编辑或短暂切换预设后仍保留自定义和原布阵");
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const test_support::TestDirectory sandbox;
    check_budget();
    check_fields();
    check_setup();
    return test_support::finish();
}
