/// @file src/ui/gui/views/game_widget.h
/// @brief 对局页：棋盘、骰子、状态栏、操作按钮与走子历史。

#pragma once

#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QString>
#include <QTimer>
#include <QWidget>
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "ai/ai.h"
#include "components/board_widget.h"
#include "components/dice_widget.h"
#include "components/toast_widget.h"
#include "core/game.h"
#include "storage/save_manager.h"

namespace gui {

/// @brief 对局主界面：左侧棋盘，右侧骰子与历史记录，顶部状态文案与三个操作按钮。
///
/// 人类固定占用 GameState::player1_side，另一方由 ai::decide_move 接管。
/// 判断“轮到谁”一律写 state.current_side == state.player1_side，不把红蓝写死，
/// 这样人类选蓝方时全部分支依然成立。
class GameWidget : public QWidget {
    Q_OBJECT
public:
    /// @brief 只搭控件与信号连接；对局本身要等 start_new_game / load_game_state。
    /// @param parent 父控件，生命周期交给 Qt 对象树
    explicit GameWidget(QWidget* parent = nullptr);

    /// @brief 开新局：重置对局状态，提交双方布阵后刷新界面。
    /// @param human_side 人类的阵营，另一阵营自动交给 AI
    /// @param human_layout 人类布阵，下标 0~5 对应 Board::setup_custom 的落位顺序
    /// @param ai_level 本局电脑档位，来自布阵对话框；整局保持不变
    void start_new_game(core::Side human_side,
                        const std::array<int, core::Board::kChessCount>& human_layout,
                        ai::Level ai_level);
    /// @brief 用存档快照覆盖当前对局；若快照停在 AI 回合会立刻把回合交给 AI。
    /// @param state 从 SaveManager 读出的完整状态
    /// @param ai_level 存档记录的电脑档位，读档后整局沿用，保证与存档时一致
    void load_game_state(const core::GameState& state, ai::Level ai_level, core::RngState rng);
    /// @brief 测试专用：覆盖三段界面延迟，默认值保持产品节奏。
    /// @param roll_ms 点击掷骰到真正掷骰的延迟（默认 400）
    /// @param after_move_ms 人类走子后到 AI 掷骰的延迟（默认 500）
    /// @param think_ms AI 掷骰后到落子的延迟（默认 800）
    /// @note 只给回归测试压缩等待时间；产品代码不调用，因此默认体验不变。
    void set_action_delays(int roll_ms, int after_move_ms, int think_ms);
    /// @brief 测试专用：改现场快照的数据库路径；空串表示关闭快照。
    /// @param path 快照数据库的相对或绝对路径
    /// @note 产品代码不调用，默认路径见 storage::kDefaultSceneDbPath。
    void set_scene_db_path(const std::string& path);

signals:

    /// @brief 用户点了“返回主页”；MainWindow 据此把栈切回菜单页。
    void exit_to_menu();

private slots:
    /// @brief 掷骰按钮：先禁用按钮并改文案，400ms 后才真正调用 game_.roll_dice()。
    void on_roll_dice_clicked();
    /// @brief roll_timer_ 的超时回调：真正执行掷骰，失败时恢复界面并提示。
    void on_roll_dice_timeout();
    /// @brief 棋盘点击的唯一入口，含取消选中、走子、换选、选中四个动作。
    /// @param pos 被点击的格；Pos.x 是行号，Pos.y 是列号
    void on_cell_clicked(core::Pos pos);
    /// @brief 返回主页：先停掉尚未执行的延迟动作，再发 exit_to_menu。
    /// @note 不清空 game_，也不把异常中止态复位；下次开新局/读档统一覆盖。
    void on_exit_clicked();
    /// @brief 保存按钮：暂停尚未执行的延迟动作，弹保存对话框，确认后写库。
    /// @note 对话框关闭后按原剩余时间恢复定时器，保证“点击保存时看到的就是存下的局面”。
    void on_save_clicked();

private:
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
    /// @note 状态文案与按钮可用性是一组联动，改一边必须同步改另一边。
    void update_ui();
    /// @brief 取消所有尚未执行的延迟动作：掷骰 400ms、AI 500/800ms。
    /// @note 开新局与读档必须先调用它，否则上一局排队的回调会作用到新局上。
    void cancel_pending_actions();
    /// @brief 定时器回调：AI 回合先掷骰，800ms 后再向 ai::decide_move 要着法。
    void handle_ai_turn();
    /// @brief 用悬浮 Toast 提示一句，到期自动消失。
    /// @param msg 提示正文
    void show_message(const QString& msg);
    /// @brief 若当前不是人类回合且未分胜负，就安排一次延迟的 handle_ai_turn()。
    void trigger_ai_if_needed();
    /// @brief 向历史列表追加一行并滚动到底部。
    /// @param text 形如“你 R3 (0,1)→(1,1) 吃 B3”的一行文本，由 format_move 生成
    /// @param is_player 人类的一手用亮色，电脑的一手用次色，扫一眼就能分清回合归属
    void add_history_log(const QString& text, bool is_player);
    /// @brief 把当前局面、档位与随机流写进现场快照；失败只告警一次，不打断对局。
    /// @note 布阵阶段的局面会被 save_game 拒绝，这里当作“暂无可用快照”直接跳过。
    void snapshot_scene() noexcept;

    /// @brief 本回合允许移动的己方棋子所在格，供棋盘画可动圈。
    /// @return 阶段不是 Player1Thinking 时返回空
    std::vector<core::Pos> get_selectable_positions() const;
    /// @brief 选中某枚棋子后它能落到的全部格子，供棋盘画可达圈。
    /// @param from 起点，调用方保证是当前可动棋子之一
    /// @return 由 core::rules::check_move 逐格试出的结果，含己方棋子所在格
    std::vector<core::Pos> get_reachable_positions(core::Pos from) const;

    core::Game game_;                        ///< 唯一的对局对象，所有规则进出的门
    ai::Level ai_level_{ai::kDefaultLevel};  ///< 本局电脑档位；开新局/读档时写入，之后不变
    bool game_aborted_{false};               ///< true 时对局因电脑回合异常而中止，禁止继续操作
    QString abort_reason_;                   ///< 中止原因，仅在 game_aborted_ 为 true 时有效
    BoardWidget* board_widget_ = nullptr;    ///< 棋盘绘制者，也是 cell_clicked 的来源
    DiceWidget* dice_widget_ = nullptr;      ///< 骰子点数展示，nullopt 表示未掷
    QLabel* status_label_ = nullptr;         ///< 顶部状态文案
    QLabel* turn_pill_ = nullptr;            ///< 回合徽标，常驻显示“你 / 电脑”，颜色随状态变
    ToastWidget* toast_ = nullptr;           ///< 悬浮提示，构造末尾创建并先隐藏
    QPushButton* roll_btn_ = nullptr;        ///< 掷骰子，可用性完全由 update_ui() 决定
    QPushButton* exit_btn_ = nullptr;        ///< 返回主页，任何时候都可用
    QPushButton* save_btn_ = nullptr;        ///< 保存；未开局/中止时禁用，其余时刻可点
    QListWidget* history_list_ = nullptr;    ///< 走子历史，按发生顺序追加
    std::optional<core::Pos> selected_pos_;  ///< 人类已选起点；nullopt 表示未选

    /// 延迟动作全部用成员 QTimer 而不是 QTimer::singleShot：
    /// singleShot 没有句柄，开了新局或读了档也取消不掉，旧回调会落到新局上。
    QTimer roll_timer_;  ///< 人类掷骰的 400ms 延迟，单发
    QTimer ai_timer_;    ///< AI 回合的 500/800ms 延迟，单发；两次启动共用同一支定时器

    /// 三段延迟允许测试通过 set_action_delays 覆盖；产品默认值即下面的初值，
    /// 写成成员而不是散在 on_roll_dice_clicked / trigger_ai_if_needed / handle_ai_turn
    /// 里的字面量，测试才能把整条链路压到毫秒级而不必 sleep 真实时长。
    int roll_delay_ms_{400};        ///< on_roll_dice_clicked 里真正掷骰前的等待
    int after_move_delay_ms_{500};  ///< 人类走子后到 AI 开始回合的等待
    int think_delay_ms_{800};       ///< AI 掷骰后到落子的等待

    std::string scene_db_path_{std::string(storage::kDefaultSceneDbPath)};  ///< 现场快照数据库路径
    std::optional<storage::SaveManager>
        scene_save_;            ///< 首次写快照时才打开，避免启动即依赖可写目录
    bool scene_warned_{false};  ///< 快照写入失败只告警一次
};

}  // namespace gui
