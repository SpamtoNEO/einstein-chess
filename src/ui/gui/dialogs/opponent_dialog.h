/// @file src/ui/gui/dialogs/opponent_dialog.h
/// @brief 编辑本局自定义对手。取消时保持布阵页原来的选择。

#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>

#include "ai/opponent.h"
#include "panel_dialog.h"

namespace gui {

/// @brief 只显示和校验当前算法会用到的参数。
class OpponentDialog : public PanelDialog {
    Q_OBJECT
public:
    /// @brief 从已有对手开始编辑，应用前不修改原配置。
    explicit OpponentDialog(const ai::Opponent& original, QWidget* parent = nullptr);

    /// @brief 在对话框确认后取得通过校验的自定义对手。
    [[nodiscard]] const ai::Opponent& opponent() const;

private:
    [[nodiscard]] ai::SearchKind algorithm() const;
    [[nodiscard]] bool uses_ntuple() const;
    void refresh_fields();
    void confirm_time_limit();
    void apply();
    void show_error(QLineEdit* input, const QString& message);

    ai::Opponent opponent_;
    QComboBox* algorithm_ = nullptr;
    QComboBox* evaluation_ = nullptr;
    QLineEdit* path_ = nullptr;
    QCheckBox* endgame_ = nullptr;
    QLineEdit* depth_ = nullptr;
    QLineEdit* nodes_ = nullptr;
    QCheckBox* timed_ = nullptr;
    QLineEdit* milliseconds_ = nullptr;
    QLineEdit* minimum_ = nullptr;
    QLineEdit* playouts_ = nullptr;
    QLineEdit* exploration_ = nullptr;
    QLineEdit* leaf_depth_ = nullptr;
    QLineEdit* graph_nodes_ = nullptr;
    QLabel* hint_ = nullptr;
    QLabel* error_ = nullptr;
};

}  // namespace gui
