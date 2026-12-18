/// @file src/ui/gui/components/opponent_editor.h
/// @brief 布阵侧栏中的自定义对手表单。

#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QString>
#include <QWidget>
#include <optional>

#include "ai/config.h"

namespace gui {

/// @brief 只显示和校验当前算法会用到的参数。
class OpponentEditor : public QWidget {
    Q_OBJECT
public:
    /// @brief 第一次展开时沿用玩家选中的预设。
    explicit OpponentEditor(const ai::PlayerConfig& config, QWidget* parent = nullptr);

    /// @brief 输入无效时不提供对手，保留表单内容供玩家修正。
    [[nodiscard]] const std::optional<ai::PlayerConfig>& opponent() const;
    [[nodiscard]] const QString& error_message() const;

signals:
    void changed();

private:
    [[nodiscard]] ai::SearchKind algorithm() const;
    [[nodiscard]] bool uses_ntuple() const;
    void refresh_fields();
    void confirm_time_limit();
    [[nodiscard]] std::optional<ai::PlayerConfig> read_opponent();

    std::optional<ai::PlayerConfig> opponent_;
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
    QString error_;
};

}  // namespace gui
