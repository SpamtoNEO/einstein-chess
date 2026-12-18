/// @file src/ui/gui/dialogs/panel_dialog.cpp
/// @brief 统一卡片标题、边距和遮罩的生命周期。

#include "panel_dialog.h"

#include <QFrame>
#include <QLabel>
#include <QScreen>
#include <QVBoxLayout>

namespace gui {

PanelDialog::PanelDialog(const QString& title, int width, QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint) {
    setWindowTitle(title);
    setFixedWidth(width);
    setAttribute(Qt::WA_TranslucentBackground);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* panel = new QFrame;
    panel->setObjectName("dialogPanel");
    outer->addWidget(panel);
    column_ = new QVBoxLayout(panel);
    column_->setContentsMargins(24, 22, 24, 24);
    column_->setSpacing(12);
    auto* heading = new QLabel(title);
    heading->setObjectName("dialogTitle");
    column_->addWidget(heading);
}

void PanelDialog::resizeEvent(QResizeEvent* event) {
    QDialog::resizeEvent(event);
    if (!isVisible() || !parentWidget()) {
        return;
    }
    // 切换算法会增减表单行数。让卡片上下展开，避免底部按钮滑出屏幕。
    const auto* owner = parentWidget()->window();
    const auto area = owner->screen()->availableGeometry();
    const int top = owner->mapToGlobal(owner->rect().center()).y() - height() / 2;
    move(x(), qBound(area.top(), top, qMax(area.top(), area.bottom() + 1 - height())));
}

int PanelDialog::exec() {
    if (!parentWidget()) {
        return QDialog::exec();
    }
    auto* owner = parentWidget()->window();
    QWidget shade(owner);
    shade.setObjectName("dialogShade");
    shade.setGeometry(owner->rect());
    shade.show();
    shade.raise();
    return QDialog::exec();
}

}  // namespace gui
