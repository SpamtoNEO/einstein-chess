/// @file src/ui/gui/components/window_actions.h
/// @brief 三个页面共用主窗口的声音开关和全屏操作。

#pragma once

#include <QAction>
#include <QBoxLayout>
#include <QCheckBox>
#include <QPushButton>

#include "theme.h"

namespace gui {

struct WindowActions {
    QAction* music{};
    QAction* effects{};
    QAction* display{};

    /// @brief 无音频设备时只显示窗口切换按钮。
    void add_to(QBoxLayout& row) const {
        for (auto* action : {music, effects}) {
            if (action) {
                auto* box = new QCheckBox(action->text());
                box->setChecked(action->isChecked());
                QObject::connect(box, &QCheckBox::toggled, action, &QAction::setChecked);
                QObject::connect(action, &QAction::toggled, box, &QCheckBox::setChecked);
                row.addWidget(box);
            }
        }
        if (display) {
            auto* button = new QPushButton(display->text());
            theme::set_variant(button, QStringLiteral("link"));
            button->setObjectName("windowMode");
            button->setToolTip(QStringLiteral("切换全屏 (F11)"));
            QObject::connect(button, &QPushButton::clicked, display, &QAction::trigger);
            QObject::connect(display, &QAction::changed, button,
                             [button, action = display] { button->setText(action->text()); });
            row.addWidget(button);
        }
    }
};

}  // namespace gui
