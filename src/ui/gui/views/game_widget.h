/// @file src/ui/gui/views/game_widget.h
/// @brief 对局页：棋盘、骰子、状态栏、操作按钮与走子历史。

#pragma once

#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QThread>
#include <QTimer>
#include <QWidget>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "ai/config.h"
#include "components/board_widget.h"
#include "components/dice_widget.h"
#include "components/toast_widget.h"
#include "components/window_actions.h"
#include "core/game.h"
#include "services/ai_worker.h"
#include "storage/save_manager.h"

class QHBoxLayout;

namespace gui {

class MoveHistory;
class ResultOverlay;

/// @brief 人类控制 player1_side，电脑控制另一方。先后手由阵营决定。
class GameWidget : public QWidget {
    Q_OBJECT
public:
    /// @brief 创建控件并启动工作线程，等待开局或读档。
    /// @param parent 父控件，生命周期交给 Qt 对象树
    /// @param actions 主窗口提供的声音、全屏和帮助操作
    explicit GameWidget(QWidget* parent = nullptr, const WindowActions& actions = {});
    /// @brief 撤销本手搜索，等待工作线程退出。
    ~GameWidget() override;

    /// @brief 异步准备对手。完成后在界面线程回调一次，空消息表示成功，否则为失败原因。
    /// @pre 上一次准备已结束，期间主窗口禁止重复开局或读档。
    void prepare_opponent(const ai::PlayerConfig& opponent,
                          std::function<void(const QString&)> on_prepared);

    /// @brief 双方布阵都成功后再替换当前对局。
    /// @param human_side 人类的阵营，另一阵营自动交给 AI
    /// @param human_layout 人类布阵，下标 0~5 对应 Board::setup_custom 的落位顺序
    /// @param opponent 已准备好的电脑对手，整局保持不变。
    /// @throws std::invalid_argument 阵营或布阵不合法，原对局不变。
    void start_new_game(core::Side human_side, const core::Board::Layout& human_layout,
                        ai::PlayerConfig opponent);

    /// @brief 接管已重演的存档，恢复历史记录，若轮到电脑则自动继续。
    void load_game(core::Game game, ai::PlayerConfig opponent);

    /// @brief 从单独的现场或测试局面开始，此前没有可显示的记录。
    /// @throws std::invalid_argument 局面无效或掷骰次数越界，原对局不变。
    void load_game_state(const core::GameState& state, ai::PlayerConfig opponent,
                         core::RngState rng);
    /// @brief 打开走棋帮助，关闭后从原局面继续。
    void show_help();
    /// @brief 测试在开局或读档前设置三段展示延迟，单位为毫秒。
    /// @param roll_ms 点击掷骰到真正掷骰的延迟
    /// @param after_move_ms 进入电脑回合到首次处理动作的延迟，含读档恢复。
    /// @param think_ms AI 掷骰后到落子的最短展示时间
    void set_action_delays(int roll_ms, int after_move_ms, int think_ms);

signals:
    /// @brief 提交配置副本供工作线程加载资源。
    void prepare_requested(const ai::PlayerConfig& opponent);

    /// @brief 提交本手的局面副本，工作线程串行处理请求。
    void ai_requested(const std::shared_ptr<AiTask>& task);

    /// @brief 一次实际掷骰成功，读档和重绘已有骰面不触发。
    void dice_rolled();
    /// @brief 实际落子后通知音效层，区分吃子和玩家获胜。
    void piece_moved(bool captured, bool won);

    /// @brief 已取消对局的待执行动作，请求主窗口返回主页。
    void exit_to_menu();

private slots:
    void on_roll_dice_clicked();
    void on_roll_dice_timeout();
    void on_cell_clicked(core::Pos pos);
    // 相同局面也可能来自不同的对局，只接受当前任务的结果。
    void on_ai_finished(const std::shared_ptr<AiTask>& task, const AiResult& result);
    void on_exit_clicked();
    void on_save_clicked();

private:
    QHBoxLayout* make_toolbar(const WindowActions& actions);
    QWidget* make_side_panel();

    void enter_game(core::Game&& game, ai::PlayerConfig opponent);

    // 空值表示暂停前定时器未运行，恢复时无需启动。
    struct PendingActions {
        std::optional<int> roll_remaining_ms;
        std::optional<int> ai_remaining_ms;
    };

    // 对话框关闭时由守卫恢复计时，再处理暂停期间收到的电脑走法。
    [[nodiscard]] auto pause_for_dialog();
    PendingActions pause_action_timers();
    void resume_action_timers(const PendingActions& paused);

    // 仅在界面记录异常并暂停操作，保留出错前的局面。
    void abort_game(const QString& reason);
    void update_ui();
    void update_status(const core::GameState& state, const std::vector<core::Pos>& targets);
    void cancel_pending_actions();
    void handle_ai_turn();
    void start_ai_search();
    // 结果已到、展示计时结束且对话框已关闭时才处理本手。
    void finish_ai_turn();
    // 人类和电脑共用落子入口。失败返回原因，成功后刷新并安排下一回合。
    [[nodiscard]] std::optional<QString> try_move(core::Move move);
    void trigger_ai_if_needed();
    // 现场快照只记当前局面、骰序和对手配置，布阵阶段跳过。
    void snapshot_scene() noexcept;

    [[nodiscard]] std::vector<core::Pos> get_selectable_positions() const;

    [[nodiscard]] bool can_player_move() const;
    // 从本回合的合法走法中筛选，也包含能吃到己方棋子的格子。
    [[nodiscard]] std::vector<core::Pos> get_reachable_positions(core::Pos from) const;

    core::Game game_;
    ai::PlayerConfig opponent_;
    std::optional<QString> abort_reason_;  ///< 电脑回合异常时保留原因，并禁止继续操作。

    BoardWidget* board_widget_ = nullptr;
    DiceWidget* dice_widget_ = nullptr;
    QLabel* status_label_ = nullptr;
    QLabel* turn_pill_ = nullptr;
    ToastWidget* toast_ = nullptr;
    ResultOverlay* result_ = nullptr;
    QPushButton* roll_btn_ = nullptr;
    QPushButton* save_btn_ = nullptr;
    QPushButton* error_details_ = nullptr;
    MoveHistory* history_ = nullptr;
    std::optional<core::Pos> selected_pos_;  ///< 人类已选起点；nullopt 表示未选

    QThread ai_thread_;
    AiWorker* worker_;
    std::shared_ptr<AiTask> ai_task_;    ///< 对象身份区分每一手，即使重复读入同一局面
    std::optional<AiResult> ai_result_;  ///< 仅界面线程访问，等展示结束和对话框关闭后消费
    bool paused_{false};                 ///< 对话框的嵌套事件循环仍可收到计算结果

    // 使用可停止的定时器，以便读档、开新局或退出时取消延迟动作。
    QTimer roll_timer_;
    QTimer ai_timer_;

    int roll_delay_ms_{400};        ///< on_roll_dice_clicked 里真正掷骰前的等待
    int after_move_delay_ms_{500};  ///< 进入电脑回合后首次处理动作前的等待
    int think_delay_ms_{800};       ///< 展示电脑骰点的最短时间，搜索同时进行

    std::optional<storage::SaveManager>
        scene_save_;            ///< 首次写快照时才打开，避免启动即依赖可写目录
    bool scene_warned_{false};  ///< 快照写入失败只告警一次
};

}  // namespace gui
