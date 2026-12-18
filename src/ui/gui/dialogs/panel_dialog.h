/// @file src/ui/gui/dialogs/panel_dialog.h
/// @brief 游戏内提示、确认和表单共用的模态卡片。

#pragma once

#include <QDialog>

class QPushButton;
class QVBoxLayout;

namespace gui {

/// @brief 保留 QDialog 的确认、取消与 Esc 行为，弹出时压暗父窗口。
class PanelDialog : public QDialog {
public:
    static void alert(QWidget* parent, const QString& title, const QString& message);
    /// @brief 默认取消，只有明确选择操作按钮时才返回 true。
    [[nodiscard]] static bool confirm(QWidget* parent, const QString& title, const QString& message,
                                      const QString& action);

    int exec() override;

protected:
    PanelDialog(const QString& title, int width, QWidget* parent);
    void resizeEvent(QResizeEvent* event) override;

    enum class DefaultButton { Action, Cancel };
    /// @brief 接好取消按钮，操作按钮由调用方连接到相应的校验或确认逻辑。
    [[nodiscard]] QPushButton* add_actions(const QString& action,
                                           DefaultButton initial = DefaultButton::Action);

    QVBoxLayout* column_;  ///< 标题下方依次追加表单与操作按钮。

private:
    PanelDialog(const QString& title, const QString& message, QWidget* parent);
};

}  // namespace gui
