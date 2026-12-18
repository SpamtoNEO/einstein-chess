/// @file tests/gui/gui_fixture.h
/// @brief GUI 测试共用的控件查找和固定局面。

#pragma once

#include <QApplication>
#include <QDir>
#include <QFontDatabase>
#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QWidget>

#include "game_fixture.h"
#include "theme.h"

namespace test_support {

/// @brief Windows 的离屏插件可能看不到系统字体，先注册本机字体再使用正式界面样式。
inline void apply_gui_theme(QApplication& app) {
#ifdef Q_OS_WIN
    if (app.platformName() == QStringLiteral("offscreen")) {
        const QDir fonts(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts"));
        for (const auto& name : {QStringLiteral("msyh.ttc"), QStringLiteral("msyhbd.ttc")}) {
            if (fonts.exists(name)) {
                QFontDatabase::addApplicationFont(fonts.filePath(name));
            }
        }
    }
#endif
    gui::theme::apply(app);
}

/// @brief 按文本查找按钮，避免依赖控件创建顺序。
inline QPushButton* find_button(QWidget& root, const QString& text) {
    for (QPushButton* button : root.findChildren<QPushButton*>()) {
        if (button->text() == text) {
            return button;
        }
    }
    return nullptr;
}

/// @brief 判断对话框里是否存在包含指定文本的 QLabel。
inline bool has_label(QWidget& root, const QString& needle) {
    for (QLabel* label : root.findChildren<QLabel*>()) {
        if (label->text().contains(needle)) {
            return true;
        }
    }
    return false;
}

/// @brief 轮到蓝方电脑走子，任何合法走法都会把回合交给人类。
inline core::GameState make_ai_thinking_state() {
    auto state = make_thinking_state(core::Side::Blue, 1);
    put_piece(state, {0, 0}, core::Side::Red, 1);
    put_piece(state, {4, 4}, core::Side::Blue, 1);
    return state;
}

}  // namespace test_support
