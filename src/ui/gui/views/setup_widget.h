/// @file src/ui/gui/views/setup_widget.h
/// @brief 开局前选择阵营、电脑对手和棋子排列。

#pragma once

#include <QWidget>
#include <optional>

#include "ai/opponent.h"
#include "components/setup_board.h"
#include "components/window_actions.h"

class QComboBox;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace gui {

/// @brief 布阵页保留最近一次的阵营和对手选择，每次进入时收回棋子。
class SetupWidget : public QWidget {
    Q_OBJECT
public:
    explicit SetupWidget(QWidget* parent = nullptr, const WindowActions& actions = {});

    /// @brief 从主页进入新一局时清空棋盘。
    void begin_setup();
    /// @brief 取得当前预设或自定义对手。
    [[nodiscard]] ai::Opponent get_opponent() const;

signals:
    /// @brief 玩家返回主页，不启动对局。
    void back_requested();
    /// @brief 仅在布阵完整且通过规则校验后发出。
    void game_requested(core::Side side, const core::Board::Layout& pieces,
                        const ai::Opponent& opponent);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void add_opponent_controls(QVBoxLayout& column);
    void update_opponent_hint();
    void edit_opponent();
    void update_actions();
    void confirm();

    SetupBoard* board_;
    QLabel* progress_;
    QPushButton* fill_button_;
    QPushButton* start_button_;
    QComboBox* level_combo_;
    QLabel* opponent_hint_;
    QPushButton* edit_button_;
    ai::Level last_preset_ = ai::kDefaultLevel;
    std::optional<ai::Opponent> custom_;
};

}  // namespace gui
