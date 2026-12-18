/// @file src/ui/gui/dialogs/panel_dialog.h
/// @brief 存档和自定义对手共用的模态卡片。

#pragma once

#include <QDialog>

class QVBoxLayout;

namespace gui {

/// @brief 保留 QDialog 的确认、取消与 Esc 行为，弹出时压暗父窗口。
class PanelDialog : public QDialog {
public:
    int exec() override;

protected:
    PanelDialog(const QString& title, int width, QWidget* parent);
    void resizeEvent(QResizeEvent* event) override;

    QVBoxLayout* column_;  ///< 标题下方依次追加表单与操作按钮。
};

}  // namespace gui
