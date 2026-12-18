/// @file src/ui/gui/theme.cpp
/// @brief 应用和界面测试共用的字体与样式表。

#include "theme.h"

#include <QApplication>
#include <QDebug>
#include <QFile>
#include <QFont>
#include <QFontDatabase>

namespace gui::theme {

void apply(QApplication& app) {
    const auto family = QStringLiteral("Microsoft YaHei UI");
    if (QFontDatabase::families().contains(family)) {
        app.setFont(QFont(family, 10));
    }
    QFile style(QStringLiteral(":/style.qss"));
    if (style.open(QFile::ReadOnly | QFile::Text)) {
        app.setStyleSheet(QString::fromUtf8(style.readAll()));
    } else {
        qWarning() << "QSS 加载失败" << style.errorString();
    }
}

}  // namespace gui::theme
