/// @file src/ui/gui/views/game_widget.h
/// @brief 对局页：棋盘、骰子、状态栏、操作按钮与走子历史。

#pragma once

#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QString>
#include <QThread>
#include <QTimer>
#include <QWidget>
#include <memory>
#include <optional>
#include <vector>

#include "ai/opponent.h"
#include "components/audio_actions.h"
#include "components/board_widget.h"
#include "components/dice_widget.h"
#include "components/toast_widget.h"
#include "core/game.h"
#include "services/ai_worker.h"
#include "storage/save_manager.h"

namespace gui {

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
    /// @param audio 主窗口提供的声音开关
    explicit GameWidget(QWidget* parent = nullptr, const AudioActions& audio = {});
    /// @brief 撤销本手搜索，等待工作线程退出。
    ~GameWidget() override;

    /// @brief 开新局：重置对局状态，提交双方布阵后刷新界面。
    /// @param human_side 人类的阵营，另一阵营自动交给 AI
    /// @param human_layout 人类布阵，下标 0~5 对应 Board::setup_custom 的落位顺序
    /// @param opponent 布阵页选定的对手，整局保持不变
    void start_new_game(core::Side human_side, const core::Board::Layout& human_layout,
                        ai::Opponent opponent);
    /// @brief 用存档快照覆盖当前对局；若快照停在 AI 回合会立刻把回合交给 AI。
    /// @param state 从 SaveManager 读出的完整状态
    /// @param opponent 存档记录的对手
    /// @param rng 存档记录的种子和已掷次数
    void load_game_state(const core::GameState& state, ai::Opponent opponent, core::RngState rng);
    /// @brief 测试专用：覆盖三段界面延迟，默认值保持产品节奏。
    /// @param roll_ms 点击掷骰到真正掷骰的延迟
    /// @param after_move_ms 人类走子后到 AI 掷骰的延迟
    /// @param think_ms AI 掷骰后到落子的最短展示时间
    /// @note 只给回归测试压缩等待时间；产品代码不调用，因此默认体验不变。
    void set_action_delays(int roll_ms, int after_move_ms, int think_ms);

signals:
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
    /// @brief 接管准备好的对局，重置界面并按当前行棋方安排下一步。
    void enter_game(core::Game&& game, ai::Opponent opponent);

    /// @brief 暂停两个延迟定时器时需要记住的剩余时间。
    /// @note nullopt 表示该定时器当时没有运行；有值表示恢复时应等待的毫秒数。
    struct PendingActions {
        std::optional<int> roll_remaining_ms;
        std::optional<int> ai_remaining_ms;
    };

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
    void update_status(const core::GameState& state);
    /// @brief 取消延迟动作、正在运行的搜索和待落子的结果。
    /// @note 开新局与读档必须先调用它，否则上一局排队的回调会作用到新局上。
    void cancel_pending_actions();
    /// @brief 展示时间到达后，按阶段掷骰或尝试落子。
    void handle_ai_turn();
    /// @brief 在展示骰点的同时开始计算。
    void start_ai_search();
    /// @brief 结果到达、展示结束、保存关闭三个条件都满足时才处理本手。
    void finish_ai_turn();
    /// @brief 落子后刷新棋盘、保存现场，再展示胜负或安排下一回合。
    void after_move(bool captured);
    /// @brief 用悬浮 Toast 提示一句，到期自动消失。
    /// @param msg 提示正文
    void show_message(const QString& msg);
    /// @brief 若轮到电脑就安排回合，读入已掷骰的局面时直接开始搜索。
    void trigger_ai_if_needed();
    /// @brief 向历史列表追加一行并滚动到底部。
    /// @param text 形如“你 R3 (0,1)→(1,1) 吃 B3”的一行文本，由 format_move 生成
    /// @param is_player 人类的一手用亮色，电脑的一手用次色，扫一眼就能分清回合归属
    void add_history_log(const QString& text, bool is_player);
    /// @brief 把当前局面、档位与随机流写进现场快照；失败只告警一次，不打断对局。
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
    std::vector<core::Pos> get_reachable_positions(core::Pos from) const;

    core::Game game_;                        ///< 唯一的对局对象，所有规则进出的门
    ai::Opponent opponent_;                  ///< 本局对手，开新局或读档时替换
    bool game_aborted_{false};               ///< true 时对局因电脑回合异常而中止，禁止继续操作
    QString abort_reason_;                   ///< 中止原因，仅在 game_aborted_ 为 true 时有效
    BoardWidget* board_widget_ = nullptr;    ///< 棋盘绘制者，也是 cell_clicked 的来源
    DiceWidget* dice_widget_ = nullptr;      ///< 骰子点数展示，nullopt 表示未掷
    QLabel* status_label_ = nullptr;         ///< 顶部状态文案
    QLabel* turn_pill_ = nullptr;            ///< 回合徽标，常驻显示“你 / 电脑”，颜色随状态变
    ToastWidget* toast_ = nullptr;           ///< 悬浮提示，构造末尾创建并先隐藏
    ResultOverlay* result_ = nullptr;        ///< 本局最后一手落定后才显示
    QPushButton* roll_btn_ = nullptr;        ///< 掷骰子，可用性完全由 update_ui() 决定
    QPushButton* exit_btn_ = nullptr;        ///< 返回主页，任何时候都可用
    QPushButton* save_btn_ = nullptr;        ///< 保存；未开局/中止时禁用，其余时刻可点
    QLabel* empty_history_ = nullptr;        ///< 尚无走子记录时显示
    QListWidget* history_list_ = nullptr;    ///< 走子历史，按发生顺序追加
    std::optional<core::Pos> selected_pos_;  ///< 人类已选起点；nullopt 表示未选

    QThread ai_thread_;
    std::shared_ptr<AiTask> ai_task_;    ///< 对象身份区分每一手，即使重复读入同一局面
    std::optional<AiResult> ai_result_;  ///< 仅界面线程访问，等展示或保存结束后消费
    bool saving_{false};                 ///< 保存对话框的嵌套事件循环仍可收到计算结果

    /// 延迟动作全部用成员 QTimer 而不是 QTimer::singleShot：
    /// singleShot 没有句柄，开了新局或读了档也取消不掉，旧回调会落到新局上。
    QTimer roll_timer_;  ///< 人类掷骰的延迟，单发
    QTimer ai_timer_;    ///< AI 回合的延迟，单发；两次启动共用同一支定时器

    /// 三段延迟允许测试通过 set_action_delays 覆盖；产品默认值即下面的初值，
    /// 写成成员而不是散在 on_roll_dice_clicked / trigger_ai_if_needed / handle_ai_turn
    /// 里的字面量，测试才能把整条链路压到毫秒级而不必 sleep 真实时长。
    int roll_delay_ms_{400};        ///< on_roll_dice_clicked 里真正掷骰前的等待
    int after_move_delay_ms_{500};  ///< 人类走子后到 AI 开始回合的等待
    int think_delay_ms_{800};       ///< 展示电脑骰点的最短时间，搜索同时进行

    std::optional<storage::SaveManager>
        scene_save_;            ///< 首次写快照时才打开，避免启动即依赖可写目录
    bool scene_warned_{false};  ///< 快照写入失败只告警一次
};

}  // namespace gui
