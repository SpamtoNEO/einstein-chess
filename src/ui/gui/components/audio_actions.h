/// @file src/ui/gui/components/audio_actions.h
/// @brief 三个页面共享同一对声音开关，页面切换不重置选项。

#pragma once

#include <QAction>
#include <QBoxLayout>
#include <QCheckBox>

namespace gui {

struct AudioActions {
    QAction* music{};
    QAction* effects{};

    /// @brief 在当前页插入与主窗口同步的复选框。无播放设备时省略这组控件。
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
    }
};

}  // namespace gui
