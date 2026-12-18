/// @file tests/gui/gui_opponent_test.cpp
/// @brief 从布阵页选对手，检查预算联动、切换算法、权重校验和草稿保留。

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <stdexcept>

#include "ai/ai.h"
#include "ai/ntuple.h"
#include "ai/opponent.h"
#include "gui_fixture.h"
#include "main_window.h"
#include "qt_wait.h"
#include "test_directory.h"
#include "test_support.h"
#include "views/game_widget.h"
#include "views/setup_widget.h"

using test_support::expect;

namespace {

template <typename T>
T* field(QWidget& page, const QString& name = {}) {
    auto* input = page.findChild<T*>(name);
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

void select_mode(gui::SetupWidget& setup, const QString& text) {
    auto* button = test_support::find_button(setup, text);
    if (!button) {
        throw std::runtime_error("未找到对手选项 " + text.toStdString());
    }
    button->click();
    QApplication::processEvents();
}

void check_budget() {
    gui::SetupWidget setup;
    setup.resize(1000, 720);
    setup.show();
    select_mode(setup, QStringLiteral("自定义"));
    auto* minimum = field<QLineEdit>(setup, QStringLiteral("minDepth"));
    auto* depth = field<QLineEdit>(setup, QStringLiteral("maxDepth"));
    auto* nodes = field<QLineEdit>(setup, QStringLiteral("nodeBudget"));
    auto* timed = field<QCheckBox>(setup, QStringLiteral("timed"));
    auto* ms = field<QLineEdit>(setup, QStringLiteral("timeBudget"));
    auto* start = field<QPushButton>(setup, QStringLiteral("startGame"));
    expect(start->isEnabled() && !minimum->isVisible() && !ms->isEnabled(),
           "固定深度隐藏起始深度并禁用时限");
    depth->setText(QStringLiteral("0"));
    auto* error = field<QLabel>(setup, QStringLiteral("opponentError"));
    expect(!start->isEnabled() && error->isVisible() &&
               error->text().contains(QStringLiteral("节点预算")),
           "拒绝没有终止条件的配置");
    nodes->setText(QStringLiteral("1000"));
    expect(minimum->isVisible() && start->isEnabled(), "只设置节点预算也会逐层加深");
    nodes->setText(QStringLiteral("0"));
    set_time_limit(*timed, TimeLimitReply::Cancel);
    set_time_limit(*timed, TimeLimitReply::Escape);
    set_time_limit(*timed, TimeLimitReply::Return);
    expect(!ms->isEnabled() && !minimum->isVisible(), "取消限时恢复固定深度");
    set_time_limit(*timed, TimeLimitReply::Enable);
    expect(ms->isEnabled() && minimum->isVisible() && ms->selectedText() == ms->text() &&
               ms->text().toInt() == ai::kBotzoneConfig.expectiminimax.time_budget_ms,
           "启用限时后选中默认毫秒数，也可设置起始深度");
    ms->setText(QStringLiteral("420"));
    minimum->setText(QStringLiteral("4"));
    depth->setText(QStringLiteral("3"));
    expect(!start->isEnabled() && !setup.get_opponent(), "拒绝高于最大深度的起始深度");
    depth->setText(QStringLiteral("0"));
    nodes->setText(QStringLiteral("7500"));
    const auto choice = setup.get_opponent();
    if (!choice) {
        expect(false, "合法预算能生成自定义对手");
        return;
    }
    const auto& search = choice->expectiminimax;
    expect(start->isEnabled() && search.min_depth == 4 && search.max_depth == 0 &&
               search.node_budget == 7500 && search.time_budget_ms == 420,
           "同时保留两项预算和起始深度");
}

void check_fields() {
    gui::SetupWidget setup;
    setup.resize(1000, 720);
    setup.show();
    select_mode(setup, QStringLiteral("自定义"));
    auto* algorithm = field<QComboBox>(setup, QStringLiteral("algorithm"));
    auto* evaluation = field<QComboBox>(setup, QStringLiteral("evaluation"));
    auto* path = field<QLineEdit>(setup, QStringLiteral("weightsPath"));
    auto* exploration = field<QLineEdit>(setup, QStringLiteral("exploration"));
    auto* start = field<QPushButton>(setup, QStringLiteral("startGame"));
    field<QLineEdit>(setup, QStringLiteral("nodeBudget"))->setText(QStringLiteral("3500"));
    algorithm->setCurrentIndex(algorithm->findData(static_cast<int>(ai::SearchKind::Mcts)));
    expect(exploration->isVisible() &&
               !field<QLineEdit>(setup, QStringLiteral("minDepth"))->isVisible(),
           "MCTS 隐藏期望搜索的预算");
    exploration->setText(QStringLiteral("0"));
    expect(!start->isEnabled(), "拒绝非正探索系数");
    exploration->setText(QStringLiteral("0.75"));
    evaluation->setCurrentIndex(evaluation->findData(static_cast<int>(ai::EvalKind::Ntuple)));
    path->setText(QStringLiteral("自定义 权重.bin"));
    field<QCheckBox>(setup, QStringLiteral("useEndgame"))->setChecked(false);
    const auto opponent = setup.get_opponent();
    expect(opponent && opponent->search == ai::SearchKind::Mcts &&
               opponent->mcts.exploration == 0.75 && !opponent->expectiminimax.has_budget() &&
               opponent->weights_path == QFileInfo(path->text()).absoluteFilePath().toStdString() &&
               !opponent->endgame_enabled(),
           "MCTS 保留权重和探索系数，隐藏的预算不会带入 MCTS");

    algorithm->setCurrentIndex(algorithm->findData(static_cast<int>(ai::SearchKind::Defense)));
    expect(!evaluation->isVisible() && !path->isVisible() &&
               !field<QCheckBox>(setup, QStringLiteral("useEndgame"))->isVisible(),
           "防守档不显示搜索和评估参数");
    const auto defense = setup.get_opponent();
    expect(defense && defense->search == ai::SearchKind::Defense && defense->weights_path.empty() &&
               defense->eval == ai::EvalKind::Race,
           "切换到基线算法会丢弃隐藏的权重");
}

void check_missing_weights() {
    gui::MainWindow window;
    window.show();
    auto* new_game = test_support::find_button(window, QStringLiteral("开始新游戏"));
    if (!new_game) {
        expect(false, "主页能开始新对局");
        return;
    }
    new_game->click();
    auto* setup = field<gui::SetupWidget>(window);
    select_mode(*setup, QStringLiteral("自定义"));
    auto* evaluation = field<QComboBox>(*setup, QStringLiteral("evaluation"));
    evaluation->setCurrentIndex(evaluation->findData(static_cast<int>(ai::EvalKind::Ntuple)));
    field<QCheckBox>(*setup, QStringLiteral("useEndgame"))->setChecked(false);
    auto* path = field<QLineEdit>(*setup, QStringLiteral("weightsPath"));
    path->setText(QStringLiteral("自定义 权重.bin"));
    auto* start = field<QPushButton>(*setup, QStringLiteral("startGame"));
    bool warned = false;
    QTimer dismiss;
    QObject::connect(&dismiss, &QTimer::timeout, &window, [&] {
        if (auto* alert = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            const auto* details = alert->findChild<QPlainTextEdit*>();
            warned = test_support::has_label(*alert, QStringLiteral("无法打开")) ||
                     (details && details->toPlainText().contains(QStringLiteral("无法打开")));
            alert->accept();
        }
    });
    dismiss.start(5);
    start->click();
    expect(!start->isEnabled() && setup->isVisible(), "准备结果返回前禁止重复开局");
    expect(test_support::wait_until([&] { return warned; }, 5000, "缺少权重提示") &&
               setup->isVisible() && start->isEnabled() && path->isVisible() &&
               path->text() == QStringLiteral("自定义 权重.bin"),
           "权重缺失时可留在原处修正");
    dismiss.stop();
    ai::detail::NtupleWeights{}.save(path->text().toStdString());
    start->click();
    auto* game = field<gui::GameWidget>(window);
    expect(test_support::wait_until([&] { return game->isVisible(); }, 5000, "加载权重"),
           "补齐权重后直接按原参数开局");
}

void check_small_window() {
    gui::SetupWidget setup;
    setup.resize(800, 550);
    setup.show();
    select_mode(setup, QStringLiteral("自定义"));
    auto* evaluation = field<QComboBox>(setup, QStringLiteral("evaluation"));
    evaluation->setCurrentIndex(evaluation->findData(static_cast<int>(ai::EvalKind::Ntuple)));
    field<QLineEdit>(setup, QStringLiteral("nodeBudget"))->setText(QStringLiteral("5000"));
    field<QLineEdit>(setup, QStringLiteral("minDepth"))->setText(QStringLiteral("0"));
    QApplication::processEvents();
    auto* error = field<QLabel>(setup, QStringLiteral("opponentError"));
    auto* start = field<QPushButton>(setup, QStringLiteral("startGame"));
    const auto location = start->mapTo(&setup, QPoint{});
    bool scrolled = false;
    for (auto* area : setup.findChildren<QScrollArea*>()) {
        if (area->isVisible()) {
            auto* bar = area->verticalScrollBar();
            bar->setValue(bar->maximum());
            scrolled = bar->value() > 0;
            expect(area->horizontalScrollBar()->maximum() == 0, "小窗口的表单不需要横向滚动");
        }
    }
    expect(scrolled && start->mapTo(&setup, QPoint{}) == location && !start->isEnabled() &&
               !start->visibleRegion().isEmpty() && !error->visibleRegion().isEmpty(),
           "滚动表单时开局按钮和错误原因都留在原处");
}

void check_setup() {
    gui::SetupWidget setup;
    setup.resize(1000, 720);
    setup.show();
    auto* board = field<gui::SetupBoard>(setup);
    auto* start = field<QPushButton>(setup, QStringLiteral("startGame"));
    board->fill_remaining();
    const auto layout = board->pieces();
    const auto initial = setup.get_opponent();
    expect(initial && ai::same_strategy(*initial, ai::level_preset()), "开局选中默认对手");
    for (const auto& preset : ai::kLevelPresets) {
        auto* button = field<QPushButton>(setup, QString::fromUtf8(preset.token));
        button->click();
        const auto selected = setup.get_opponent();
        expect(button->isVisible() && button->isChecked() &&
                   test_support::has_label(*button, QString::fromUtf8(preset.name)) &&
                   test_support::has_label(*button, QString::fromUtf8(preset.hint)) && selected &&
                   ai::same_strategy(*selected, preset.config),
               "切换预设时对手名称、说明和实际算法一致");
    }
    field<QPushButton>(setup, QStringLiteral("graph"))->click();
    QApplication::processEvents();
    const auto board_rect = board->geometry();
    const auto play_rect = start->geometry();
    select_mode(setup, QStringLiteral("自定义"));
    const auto custom = setup.get_opponent();
    expect(custom && ai::same_strategy(*custom, ai::level_preset(ai::Level::Graph)),
           "切换到自定义但不改参数，开局得到完全相同的图搜索配置");
    auto* nodes = field<QLineEdit>(setup, QStringLiteral("graphNodes"));
    expect(nodes->isVisible() && !QApplication::activeModalWidget(),
           "从图搜索预设直接展开自定义参数");
    expect(board->geometry() == board_rect && start->geometry() == play_rect,
           "切换模式时棋盘和开局按钮不移动");
    nodes->setText(QString::number(ai::kMaxGraphNodes + 1));
    expect(!setup.get_opponent() && !start->isEnabled(), "图预算超限不能开局");
    select_mode(setup, QStringLiteral("预设"));
    const auto preset = setup.get_opponent();
    expect(start->isEnabled() && preset &&
               ai::same_strategy(*preset, ai::level_preset(ai::Level::Graph)),
           "隐藏的错误不影响原预设");
    select_mode(setup, QStringLiteral("自定义"));
    expect(!start->isEnabled() && nodes->text().toInt() > ai::kMaxGraphNodes,
           "切回来保留未完成的编辑和校验提示");
    nodes->setText(QStringLiteral("321"));
    bool back = false;
    QObject::connect(&setup, &gui::SetupWidget::back_requested, [&] { back = true; });
    nodes->setFocus();
    QApplication::processEvents();
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(nodes, &escape);
    expect(!back && !nodes->hasFocus() && nodes->text() == QStringLiteral("321") &&
               board->pieces() == layout,
           "在输入框按 Esc 保留参数和布阵");
    QApplication::sendEvent(&setup, &escape);
    expect(back, "结束输入后 Esc 仍可返回主页");
    select_mode(setup, QStringLiteral("预设"));
    field<QPushButton>(setup, QStringLiteral("random"))->click();
    select_mode(setup, QStringLiteral("自定义"));
    const auto choice = setup.get_opponent();
    expect(choice && choice->graph.max_nodes == 321 && choice->search == ai::SearchKind::Graph &&
               layout == board->pieces(),
           "短暂切换预设后仍保留自定义和原布阵");
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    test_support::apply_gui_theme(app);
    const test_support::TestDirectory sandbox;
    check_budget();
    check_fields();
    check_missing_weights();
    check_small_window();
    check_setup();
    return test_support::finish();
}
