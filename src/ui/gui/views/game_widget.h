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

/// @brief 对局主界面，左侧棋盘，右侧骰子与历史记录，顶部提示当前回合。
///
/// 人类固定占用 GameState::player1_side，另一方由 ai::decide_move 接管。
/// 判断“轮到谁”一律写 state.current_side == state.player1_side，不把红蓝写死，
/// 这样人类选蓝方时全部分支依然成立。
class GameWidget : public QWidget {
    Q_OBJECT
public:
    /// @brief 创建控件并启动工作线程，等待开局或读档。
    /// @param parent 父控件，生命周期交给 Qt 对象树
    /// @param actions 主窗口提供的声音、全屏和帮助操作
    explicit GameWidget(QWidget* parent = nullptr, const WindowActions& actions = {});
    /// @brief 撤销本手搜索，等待工作线程退出。
    ~GameWidget() override;

    /// @brief 等待工作线程准备好对手，再在界面线程回调。空消息表示成功。
    /// @pre 上一次准备已结束，期间主窗口禁止重复开局或读档。
    void prepare_opponent(const ai::PlayerConfig& opponent,
                          std::function<void(const QString&)> on_prepared);

    /// @brief 开新局：重置对局状态，提交双方布阵后刷新界面。
    /// @param human_side 人类的阵营，另一阵营自动交给 AI
    /// @param human_layout 人类布阵，下标 0~5 对应 Board::setup_custom 的落位顺序
    /// @param opponent 布阵页选定的对手，整局保持不变
    void start_new_game(core::Side human_side, const core::Board::Layout& human_layout,
                        ai::PlayerConfig opponent);
    /// @brief 接管已重演的存档，若轮到电脑则自动继续。
    void load_game(core::Game game, ai::PlayerConfig opponent);
    /// @brief 从单独的现场或测试局面开始，之前没有可显示的记录。
    void load_game_state(const core::GameState& state, ai::PlayerConfig opponent,
                         core::RngState rng);
    /// @brief 打开走棋帮助，关闭后从原局面继续。
    void show_help();
    /// @brief 测试专用：覆盖三段界面延迟，默认值保持产品节奏。
    /// @param roll_ms 点击掷骰到真正掷骰的延迟
    /// @param after_move_ms 人类走子后到 AI 掷骰的延迟
    /// @param think_ms AI 掷骰后到落子的最短展示时间
    /// @note 只给回归测试压缩等待时间；产品代码不调用，因此默认体验不变。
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

    /// @brief 用户点了“返回主页”；MainWindow 据此把栈切回菜单页。
    void exit_to_menu();

private slots:
    /// @brief 掷骰按钮：先禁用按钮并改文案，延迟调用 game_.roll_dice()。
    void on_roll_dice_clicked();
    /// @brief roll_timer_ 的超时回调：真正执行掷骰，失败时恢复界面并提示。
    void on_roll_dice_timeout();
    /// @brief 棋盘点击的唯一入口，含取消选中、走子、换选、选中四个动作。
    /// @param pos 被点击的格；Pos.x 是行号，Pos.y 是列号
    void on_cell_clicked(core::Pos pos);
    /// @brief 接收属于当前任务的走法或错误，忽略排队期间已失效的结果。
    void on_ai_finished(const std::shared_ptr<AiTask>& task, const AiResult& result);
    /// @brief 返回主页前取消延迟动作和本手搜索。
    /// @note 不清空 game_，也不把异常中止态复位；下次开新局/读档统一覆盖。
    void on_exit_clicked();
    /// @brief 保存按钮：暂停尚未执行的延迟动作，弹保存对话框，确认后写库。
    /// @note 对话框关闭后按原剩余时间恢复定时器，保证“点击保存时看到的就是存下的局面”。
    void on_save_clicked();

private:
    QHBoxLayout* make_toolbar(const WindowActions& actions);
    QWidget* make_side_panel();

    /// @brief 接管准备好的对局，重置界面并按当前行棋方安排下一步。
    void enter_game(core::Game&& game, ai::PlayerConfig opponent);

    /// @brief 暂停两个延迟定时器时需要记住的剩余时间。
    /// @note nullopt 表示该定时器当时没有运行；有值表示恢复时应等待的毫秒数。
    struct PendingActions {
        std::optional<int> roll_remaining_ms;
        std::optional<int> ai_remaining_ms;
    };

    /// @brief 暂停棋盘，返回的守卫离开作用域时恢复计时并处理暂存的电脑走法。
    [[nodiscard]] auto pause_for_dialog();
    /// @brief 读取并暂停 roll_timer_ / ai_timer_，返回各自剩余时间。
    /// @return 可直接传给 resume_action_timers 的快照
    PendingActions pause_action_timers();
    /// @brief 按暂停时记录的剩余时间重新启动对应定时器。
    /// @param paused pause_action_timers() 的返回值
    void resume_action_timers(const PendingActions& paused);

    /// @brief 中止当前对局：停表、记录原因、禁用棋盘与掷骰，等待玩家返回主页。
    /// @param reason 展示给玩家的失败原因
    /// @note 只改界面状态，不改 core::Game 的局面；异常不能被翻译成一次合法走子。
    void abort_game(const QString& reason);
    /// @brief 按当前 GameState 统一刷新棋盘高亮、骰子、状态文案与掷骰按钮可用性。
    void update_ui();
    /// @brief 同步更新回合标记、提示和掷骰按钮，避免提示与可用操作矛盾。
    void update_status(const core::GameState& state, const std::vector<core::Pos>& targets);
    /// @brief 取消延迟动作、正在运行的搜索和待落子的结果。
    /// @note 开新局与读档必须先调用它，否则上一局排队的回调会作用到新局上。
    void cancel_pending_actions();
    /// @brief 展示时间到达后，按阶段掷骰或尝试落子。
    void handle_ai_turn();
    /// @brief 在展示骰点的同时开始计算。
    void start_ai_search();
    /// @brief 结果到达、展示结束、对话框关闭三个条件都满足时才处理本手。
    void finish_ai_turn();
    /// @brief 走子失败时返回原因，成功时统一记录、刷新并安排下一回合。
    [[nodiscard]] std::optional<QString> try_move(core::Move move);
    /// @brief 若轮到电脑就安排回合，读入已掷骰的局面时直接开始搜索。
    void trigger_ai_if_needed();
    /// @brief 把当前局面、对手配置与随机流写进现场快照；失败只告警一次，不打断对局。
    /// @note 布阵阶段的局面会被 save_game 拒绝，这里当作“暂无可用快照”直接跳过。
    void snapshot_scene() noexcept;

    /// @brief 本回合允许移动的己方棋子所在格，供棋盘画可动圈。
    /// @pre can_player_move() 为真
    [[nodiscard]] std::vector<core::Pos> get_selectable_positions() const;

    /// @brief 人类已掷骰且对局仍在进行，允许点击选子或落子。
    [[nodiscard]] bool can_player_move() const;
    /// @brief 选中某枚棋子后它能落到的全部格子，供棋盘画可达圈。
    /// @param from 起点，调用方保证是当前可动棋子之一
    /// @return 从本回合合法走法中筛选出的落点，含己方棋子所在格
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

    // 开新局或读档时必须能取消旧回调。
    QTimer roll_timer_;
    QTimer ai_timer_;

    int roll_delay_ms_{400};        ///< on_roll_dice_clicked 里真正掷骰前的等待
    int after_move_delay_ms_{500};  ///< 人类走子后到 AI 开始回合的等待
    int think_delay_ms_{800};       ///< 展示电脑骰点的最短时间，搜索同时进行

    std::optional<storage::SaveManager>
        scene_save_;            ///< 首次写快照时才打开，避免启动即依赖可写目录
    bool scene_warned_{false};  ///< 快照写入失败只告警一次
};

}  // namespace gui
