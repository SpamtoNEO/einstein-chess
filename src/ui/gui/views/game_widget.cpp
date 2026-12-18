/// @file src/ui/gui/views/game_widget.cpp
/// @brief 对局页：布局搭建、输入处理、界面刷新与 AI 回合时序。
///
/// 规则判定一律委托 core::Game 与 core::rules，本文件不重复实现方向、吃子与胜负。
/// 三段过渡延迟只控制显示节奏。
/// 定时器是成员而非 QTimer::singleShot，开新局或读档时要能取消尚未触发的回调。

#include "game_widget.h"

#include <QDebug>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QScopeGuard>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <atomic>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/ai.h"
#include "components/board_row.h"
#include "components/move_history.h"
#include "components/result_overlay.h"
#include "core/rules.h"
#include "dialogs/help_dialog.h"
#include "dialogs/panel_dialog.h"
#include "dialogs/save_load_dialog.h"
#include "storage/save_manager.h"
#include "theme.h"

namespace gui {

GameWidget::GameWidget(QWidget* parent, const WindowActions& actions)
    : QWidget(parent), worker_(new AiWorker), roll_timer_(this), ai_timer_(this) {
    setObjectName(QStringLiteral("gamePage"));
    setAttribute(Qt::WA_StyledBackground);

    // 对局和结算层共用同一格，窗口缩放时由布局同步两者的范围。
    auto* layers = new QGridLayout(this);
    layers->setContentsMargins(0, 0, 0, 0);
    auto* main_layout = new QVBoxLayout();
    layers->addLayout(main_layout, 0, 0);
    main_layout->setContentsMargins(20, 16, 20, 20);
    main_layout->setSpacing(16);

    main_layout->addLayout(make_toolbar(actions));

    board_widget_ = new BoardWidget(this);
    main_layout->addLayout(new BoardRow(board_widget_, make_side_panel(), 16), 1);
    connect(board_widget_, &BoardWidget::cell_clicked, this, &GameWidget::on_cell_clicked);

    roll_timer_.setSingleShot(true);
    ai_timer_.setSingleShot(true);
    connect(&roll_timer_, &QTimer::timeout, this, &GameWidget::on_roll_dice_timeout);
    connect(&ai_timer_, &QTimer::timeout, this, &GameWidget::handle_ai_turn);

    // 临时提示只占自身大小，结算层覆盖整个对局页。
    toast_ = new ToastWidget(this);
    result_ = new ResultOverlay(this);
    layers->addWidget(result_, 0, 0);
    connect(result_, &ResultOverlay::exit_requested, this, &GameWidget::on_exit_clicked);

    // 工作对象在它所属的线程销毁。两边通过队列提交任务和交付结果。
    worker_->moveToThread(&ai_thread_);
    connect(&ai_thread_, &QThread::finished, worker_, &QObject::deleteLater);
    connect(this, &GameWidget::prepare_requested, worker_, &AiWorker::prepare);
    connect(this, &GameWidget::ai_requested, worker_, &AiWorker::search);
    connect(worker_, &AiWorker::finished, this, &GameWidget::on_ai_finished);
    ai_thread_.start();
}

GameWidget::~GameWidget() {
    cancel_pending_actions();
    ai_thread_.quit();
    ai_thread_.wait();
}

QHBoxLayout* GameWidget::make_toolbar(const WindowActions& actions) {
    auto* top_layout = new QHBoxLayout();
    top_layout->setSpacing(12);

    turn_pill_ = new QLabel(QStringLiteral("—"), this);
    turn_pill_->setObjectName(QStringLiteral("turnPill"));
    turn_pill_->setAlignment(Qt::AlignCenter);

    status_label_ = new QLabel(QStringLiteral("等待开始游戏…"), this);
    status_label_->setObjectName(QStringLiteral("statusLabel"));

    error_details_ = new QPushButton(QStringLiteral("查看详情"), this);
    theme::set_variant(error_details_, QStringLiteral("link"));
    error_details_->hide();
    connect(error_details_, &QPushButton::clicked, this, [this] {
        if (abort_reason_) {
            PanelDialog::alert(this, QStringLiteral("对局异常"), *abort_reason_);
        }
    });

    save_btn_ = new QPushButton(QStringLiteral("保存"), this);
    auto* exit_button = new QPushButton(QStringLiteral("返回主页"), this);
    save_btn_->setMinimumHeight(36);
    exit_button->setMinimumHeight(36);
    save_btn_->setMinimumWidth(76);
    exit_button->setMinimumWidth(92);

    top_layout->addWidget(turn_pill_);
    top_layout->addWidget(status_label_);
    top_layout->addWidget(error_details_);
    top_layout->addStretch();
    actions.add_to(*top_layout);
    top_layout->addWidget(save_btn_);
    top_layout->addWidget(exit_button);
    save_btn_->setEnabled(false);
    connect(exit_button, &QPushButton::clicked, this, &GameWidget::on_exit_clicked);
    connect(save_btn_, &QPushButton::clicked, this, &GameWidget::on_save_clicked);
    return top_layout;
}

QWidget* GameWidget::make_side_panel() {
    auto* side_panel = new QFrame(this);
    side_panel->setObjectName(QStringLiteral("sidePanel"));
    side_panel->setFixedWidth(248);
    auto* side_layout = new QVBoxLayout(side_panel);
    side_layout->setContentsMargins(16, 16, 16, 16);
    side_layout->setSpacing(12);

    dice_widget_ = new DiceWidget(side_panel);
    history_ = new MoveHistory(side_panel);
    auto* history_title = new QLabel(QStringLiteral("对局记录"), side_panel);
    history_title->setObjectName(QStringLiteral("sectionLabel"));

    roll_btn_ = new QPushButton(QStringLiteral("掷骰子"), side_panel);
    roll_btn_->setProperty("hasOwnSound", true);
    roll_btn_->setMinimumHeight(44);
    theme::set_variant(roll_btn_, QStringLiteral("primary"));

    side_layout->addWidget(dice_widget_);
    side_layout->addWidget(roll_btn_);
    side_layout->addSpacing(6);
    side_layout->addWidget(history_title);
    side_layout->addWidget(history_, 1);

    roll_btn_->setEnabled(false);
    connect(roll_btn_, &QPushButton::clicked, this, &GameWidget::on_roll_dice_clicked);
    return side_panel;
}

void GameWidget::prepare_opponent(const ai::PlayerConfig& opponent,
                                  std::function<void(const QString&)> on_prepared) {
    connect(worker_, &AiWorker::prepared, this, std::move(on_prepared), Qt::SingleShotConnection);
    emit prepare_requested(opponent);
}

void GameWidget::start_new_game(core::Side human_side, const core::Board::Layout& human_layout,
                                ai::PlayerConfig opponent) {
    core::Game next;
    next.prepare_new_game(human_side);
    next.submit_layout(human_side, human_layout);
    const core::Side ai_side = core::opposite_side(human_side);
    next.submit_layout(ai_side, ai::decide_layout());
    enter_game(std::move(next), std::move(opponent));
}

void GameWidget::load_game_state(const core::GameState& state, ai::PlayerConfig opponent,
                                 core::RngState rng) {
    // 局面和骰序都恢复成功后才替换当前对局。
    core::Game next(rng.seed);
    next.load_game(state);
    next.restore_rng_state(rng);
    load_game(std::move(next), std::move(opponent));
}

void GameWidget::load_game(core::Game game, ai::PlayerConfig opponent) {
    enter_game(std::move(game), std::move(opponent));
    if (game_.get_state().phase != core::Phase::GameOver &&
        opponent_.search == ai::SearchKind::Expectiminimax &&
        opponent_.expectiminimax.time_budget_ms > 0) {
        toast_->show_message(QStringLiteral("本局使用限时搜索，电脑走法可能改变"));
    }
}

void GameWidget::enter_game(core::Game&& game, ai::PlayerConfig opponent) {
    cancel_pending_actions();
    game_ = std::move(game);
    opponent_ = std::move(opponent);

    abort_reason_.reset();
    selected_pos_.reset();
    history_->reset_moves(game_);
    toast_->hide_now();
    update_ui();
    snapshot_scene();

    // 人类执蓝开局或读档时都可能轮到电脑。
    trigger_ai_if_needed();
}

void GameWidget::set_action_delays(int roll_ms, int after_move_ms, int think_ms) {
    // 只改延迟，不动对局状态；应在 start_new_game / load_game_state 之前调用。
    roll_delay_ms_ = roll_ms;
    after_move_delay_ms_ = after_move_ms;
    think_delay_ms_ = think_ms;
}

void GameWidget::snapshot_scene() noexcept {
    // 布阵阶段没有可恢复的对局快照；显式跳过，避免把“预期拒绝”用掉唯一一次告警。
    if (game_.get_state().phase == core::Phase::LayOut) {
        return;
    }
    try {
        if (!scene_save_) {
            scene_save_.emplace(storage::kDefaultSceneDbPath);
        }
        scene_save_->save_snapshot(std::string(storage::kSceneSlot),
                                   {game_.get_state(), game_.rng_state()}, opponent_);
    } catch (const std::exception& error) {
        // 快照是排查辅助，写不进去不能打断对局；只提示一次，避免刷屏。
        if (!scene_warned_) {
            scene_warned_ = true;
            qWarning() << "现场快照写入失败:" << error.what();
        }
    }
}

void GameWidget::on_exit_clicked() {
    // 不等待搜索退出，下次开新局或读档会整体覆盖当前局面。
    cancel_pending_actions();
    emit exit_to_menu();
}

void GameWidget::on_roll_dice_clicked() {
    if (abort_reason_) {
        return;
    }
    // 立刻禁用，防止延迟期间被连点造成重复掷骰。
    roll_btn_->setEnabled(false);
    status_label_->setText(QStringLiteral("🎲 正在掷骰子…"));

    // 延迟掷骰，让“正在掷骰”先渲染一帧；成员定时器便于新局或读档取消。
    roll_timer_.start(roll_delay_ms_);
}

void GameWidget::on_roll_dice_timeout() {
    try {
        game_.roll_dice();
        emit dice_rolled();
        update_ui();
        snapshot_scene();
    } catch (const std::exception& e) {
        // 正常路径不可达（按钮按阶段禁用）；失败后也必须 update_ui()，否则按钮停在禁用态。
        qDebug() << "掷骰子失败:" << e.what();
        toast_->show_message(QStringLiteral("掷骰失败: ") + QString::fromUtf8(e.what()));
        update_ui();
    }
}

auto GameWidget::pause_for_dialog() {
    // 对话框的嵌套事件循环仍会接收搜索结果。先暂存，关闭后再继续走棋。
    paused_ = true;
    const PendingActions paused = pause_action_timers();
    return qScopeGuard([this, paused]() {
        paused_ = false;
        resume_action_timers(paused);
        finish_ai_turn();
    });
}

void GameWidget::show_help() {
    [[maybe_unused]] const auto resume = pause_for_dialog();
    HelpDialog dialog(this);
    dialog.exec();
}

void GameWidget::on_save_clicked() {
    if (abort_reason_) {
        toast_->show_message(QStringLiteral("对局已中止，无法保存"));
        return;
    }

    [[maybe_unused]] const auto resume = pause_for_dialog();

    // 构造对话框时就会读库，数据库打不开也要恢复暂停的对局。
    try {
        SaveLoadDialog dialog(storage::SavedGame{game_, opponent_}, this);
        if (dialog.exec() == QDialog::Accepted) {
            toast_->show_message(QStringLiteral("游戏已保存"));
        }
    } catch (const std::exception& e) {
        PanelDialog::alert(this, QStringLiteral("保存失败"), QString::fromUtf8(e.what()));
    }
}

bool GameWidget::can_player_move() const {
    const auto& state = game_.get_state();
    return !abort_reason_ && state.phase == core::Phase::Thinking &&
           state.current_side == state.player1_side;
}

void GameWidget::on_cell_clicked(core::Pos pos) {
    if (!can_player_move()) {
        return;
    }
    const auto& state = game_.get_state();
    // 格宽取整后可能剩下几像素，点击边缘留白时不能访问棋盘。
    if (pos.x >= core::Board::kSize || pos.y >= core::Board::kSize) {
        return;
    }

    // 再点同一格 = 取消选中。
    if (selected_pos_ && *selected_pos_ == pos) {
        selected_pos_ = std::nullopt;
        update_ui();
        return;
    }

    const auto selectable = get_selectable_positions();
    const bool can_select =
        std::find(selectable.begin(), selectable.end(), pos) != selectable.end();
    if (!selected_pos_) {
        if (can_select) {
            selected_pos_ = pos;
            update_ui();
        } else if (state.board.at(pos).side == state.player1_side) {
            toast_->show_message(QStringLiteral("这个棋子本回合不能动"));
        }
        return;
    }

    // 允许吃己方棋子。先尝试落子，只有走法不合法时才把点击解释为改选。
    if (const auto error = try_move({*selected_pos_, pos})) {
        if (can_select) {
            selected_pos_ = pos;
        } else {
            selected_pos_.reset();
            toast_->show_message(QStringLiteral("移动失败: ") + *error);
        }
        update_ui();
    }
}

std::optional<QString> GameWidget::try_move(core::Move move) {
    try {
        game_.make_move(move.from, move.to);
    } catch (const std::exception& error) {
        return QString::fromUtf8(error.what());
    }

    selected_pos_.reset();
    const auto& record = game_.history().back();
    const auto& state = game_.get_state();
    history_->append_move(record, state.player1_side);
    const bool captured = record.captured.side != core::Side::None;
    emit piece_moved(captured, state.winner == state.player1_side);
    update_ui();
    snapshot_scene();
    // 只在实际落子时触发。读入终局存档或刷新界面时，保留棋盘供查看。
    if (state.phase == core::Phase::GameOver) {
        toast_->hide_now();
        result_->show_result(state);
    } else {
        trigger_ai_if_needed();
    }
    return std::nullopt;
}

void GameWidget::trigger_ai_if_needed() {
    // 中止态下棋盘与按钮都不推进对局。
    if (abort_reason_) {
        return;
    }
    const auto& state = game_.get_state();

    // 已分胜负就不能再掷骰，否则对着 GameOver 掷骰会抛异常。
    if (state.phase == core::Phase::GameOver) {
        return;
    }
    if (state.current_side == state.player1_side) {
        return;
    }

    // 读档可能已有骰点，保留原本的展示时间，不再掷一次。
    ai_timer_.start(after_move_delay_ms_);
    if (state.phase == core::Phase::Thinking) {
        start_ai_search();
    }
}

GameWidget::PendingActions GameWidget::pause_action_timers() {
    PendingActions paused;
    // 先读 remainingTime() 再 stop()，停掉之后计时信息就没了；
    // 夹到 0 以防“已到期但事件尚未派发”时返回异常值。
    if (roll_timer_.isActive()) {
        paused.roll_remaining_ms = std::max(0, roll_timer_.remainingTime());
        roll_timer_.stop();
    }
    if (ai_timer_.isActive()) {
        paused.ai_remaining_ms = std::max(0, ai_timer_.remainingTime());
        ai_timer_.stop();
    }
    return paused;
}

void GameWidget::resume_action_timers(const PendingActions& paused) {
    // 只恢复暂停时真的在运行的定时器；nullopt 表示本来就没排动作。
    if (paused.roll_remaining_ms) {
        roll_timer_.start(*paused.roll_remaining_ms);
    }
    if (paused.ai_remaining_ms) {
        ai_timer_.start(*paused.ai_remaining_ms);
    }
}

void GameWidget::cancel_pending_actions() {
    result_->hide();
    roll_timer_.stop();
    ai_timer_.stop();
    if (ai_task_) {
        ai_task_->cancelled.store(true, std::memory_order_relaxed);
        ai_task_.reset();
    }
    ai_result_.reset();
}

void GameWidget::abort_game(const QString& reason) {
    // 异常不能翻译成“过一手”去清骰/换边，否则掩盖真实缺陷；只冻结界面，保留原局面。
    cancel_pending_actions();
    abort_reason_ = reason;
    // 中止时也留一份现场：异常多半发生在掷骰或走子途中，这时局面最值得保留。
    snapshot_scene();
    selected_pos_ = std::nullopt;
    update_ui();
}

void GameWidget::handle_ai_turn() {
    // 已中止或已返回主页：排队的回调直接返回，不推进对局。
    if (abort_reason_) {
        return;
    }
    // 回调前可能读入了另一局，重新核对行棋方和阶段。
    const auto& state = game_.get_state();
    if (state.current_side == state.player1_side) {
        return;
    }

    switch (state.phase) {
        case core::Phase::LayOut:
        case core::Phase::GameOver:
            return;
        case core::Phase::ThrowingDice:
            try {
                game_.roll_dice();
                emit dice_rolled();
            } catch (const std::exception& e) {
                qDebug() << "电脑掷骰失败:" << e.what();
                abort_game(QStringLiteral("电脑掷骰失败: %1").arg(QString::fromUtf8(e.what())));
                return;
            }
            update_ui();
            snapshot_scene();
            ai_timer_.start(think_delay_ms_);
            start_ai_search();
            return;
        case core::Phase::Thinking:
            finish_ai_turn();
            return;
    }
}

void GameWidget::start_ai_search() {
    ai_task_ = std::make_shared<AiTask>(game_, opponent_);
    emit ai_requested(ai_task_);
}

void GameWidget::on_ai_finished(const std::shared_ptr<AiTask>& task, const AiResult& result) {
    if (task != ai_task_) {
        return;
    }
    ai_result_ = result;
    finish_ai_turn();
}

void GameWidget::finish_ai_turn() {
    if (!ai_result_ || paused_ || ai_timer_.isActive()) {
        return;
    }

    // 结果、定时器、关闭对话框都能触发这里。先取走结果，确保同一手只处理一次。
    const auto result = std::move(*ai_result_);
    ai_result_.reset();
    ai_task_.reset();
    if (const auto* error = std::get_if<QString>(&result)) {
        abort_game(QStringLiteral("电脑走子失败: %1").arg(*error));
        return;
    }
    if (const auto error = try_move(std::get<core::Move>(result))) {
        qDebug() << "AI 异常:" << *error;
        abort_game(QStringLiteral("电脑走子失败: %1").arg(*error));
    }
}

void GameWidget::update_ui() {
    const auto& state = game_.get_state();

    // 中止态：棋盘只显示、不接受点击；保存也禁用，异常局面不写档。
    board_widget_->setEnabled(!abort_reason_);
    save_btn_->setEnabled(!abort_reason_);
    error_details_->setVisible(abort_reason_.has_value());

    // 只有人类可操作时才计算高亮，AI 回合喂空数组。
    std::vector<core::Pos> selectable_pos;
    std::vector<core::Pos> reachable_pos;

    if (can_player_move()) {
        if (!selected_pos_) {
            // 未选中：标出本回合可动的棋子。
            selectable_pos = get_selectable_positions();
        } else {
            // 已选中：标出可达格。
            reachable_pos = get_reachable_positions(*selected_pos_);
        }
    }

    board_widget_->update_state(state, selected_pos_, selectable_pos, reachable_pos);
    dice_widget_->set_dice(state.current_dice);

    update_status(state, reachable_pos);
}

void GameWidget::update_status(const core::GameState& state,
                               const std::vector<core::Pos>& targets) {
    // 中止优先于一切：不显示回合文案，也不允许掷骰。
    if (abort_reason_) {
        turn_pill_->setText(QStringLiteral("异常"));
        theme::set_variant(turn_pill_, QStringLiteral("error"));
        status_label_->setText(QStringLiteral("对局异常，请返回主页"));
        roll_btn_->setEnabled(false);
        return;
    }

    // 文案与按钮必须成对更新，否则会出现“请掷骰子”却按钮灰的矛盾界面。
    if (state.phase == core::Phase::GameOver) {
        // 终局：展示胜者并禁用掷骰后直接返回。
        turn_pill_->setText(QStringLiteral("结束"));
        theme::set_variant(turn_pill_, QStringLiteral("ai"));
        status_label_->setText(
            QStringLiteral("%1 获胜").arg(QString::fromStdString(core::side_name(state.winner))));
        roll_btn_->setEnabled(false);
        return;
    }

    const QString dice_text =
        state.current_dice ? QString::number(*state.current_dice) : QStringLiteral("?");

    if (state.current_side == state.player1_side) {
        turn_pill_->setText(QStringLiteral("你"));
        theme::set_variant(turn_pill_, QStringLiteral("human"));
        if (state.phase == core::Phase::ThrowingDice) {
            // 全局唯一点亮掷骰按钮的组合。
            status_label_->setText(QStringLiteral("轮到你了 · 请掷骰子"));
            roll_btn_->setEnabled(true);
        } else {
            const bool can_capture_own = std::any_of(
                targets.begin(), targets.end(),
                [&](core::Pos pos) { return state.board.at(pos).side == state.current_side; });
            status_label_->setText(can_capture_own
                                       ? QStringLiteral("点虚线圈内的己子会吃掉它")
                                       : QStringLiteral("你掷出了 %1 点 · 请走棋").arg(dice_text));
            roll_btn_->setEnabled(false);
        }
    } else {
        // 电脑回合由定时器和搜索结果推进，按钮保持禁用。
        turn_pill_->setText(QStringLiteral("电脑"));
        theme::set_variant(turn_pill_, QStringLiteral("ai"));
        if (state.phase == core::Phase::ThrowingDice) {
            status_label_->setText(QStringLiteral("电脑正在掷骰子…"));
        } else {
            status_label_->setText(QStringLiteral("电脑掷出了 ") + dice_text +
                                   QStringLiteral(" 点 · 思考中…"));
        }
        roll_btn_->setEnabled(false);
    }
}

std::vector<core::Pos> GameWidget::get_selectable_positions() const {
    std::vector<core::Pos> positions;
    const auto& state = game_.get_state();

    // 规则给编号、界面要坐标，逐枚反查；查不到说明已被吃或不属于人类，跳过即可。
    const auto selectable_ids = core::rules::get_selectable_ids(state.rules_view());
    for (int id : selectable_ids) {
        const auto pos = state.board.find_piece(state.player1_side, id);
        if (pos) {
            positions.push_back(*pos);
        }
    }
    return positions;
}

std::vector<core::Pos> GameWidget::get_reachable_positions(core::Pos from) const {
    std::vector<core::Pos> positions;
    const auto moves = core::rules::collect_legal_moves(game_.get_state().rules_view());
    for (const auto& move : moves) {
        if (move.from == from) {
            positions.push_back(move.to);
        }
    }
    return positions;
}

}  // namespace gui
