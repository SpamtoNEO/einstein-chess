/// @file tests/gui/gui_style_test.cpp
/// @brief 样式表回归：加载真实 QSS 后，下拉框字体必须带点字号、展开候选列表不报警告。
///
/// 下拉框若继承像素字号，Qt 的 pointSize() 会返回 -1。只有展开列表才会触发字体警告。

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QFont>
#include <QPixmap>
#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <iostream>

#include "gui_fixture.h"
#include "qt_wait.h"
#include "test_support.h"
#include "views/setup_widget.h"

using test_support::expect;

namespace {

/// @brief 测试期间收到的 Qt 警告与严重消息，按原始文本保存。
QStringList g_messages;

/// @brief 临时消息处理器：只记录警告及以上级别，调试信息不参与断言。
void capture_message(QtMsgType type, const QMessageLogContext&, const QString& message) {
    if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg) {
        g_messages.append(message);
    }
}

/// @brief 判断一条消息是否由 QFont 的字号设置引发。
/// @param message Qt 消息原文
/// @return 命中 setPointSize 或 setPixelSize 时返回 true
bool is_font_size_warning(const QString& message) {
    return message.contains(QStringLiteral("setPointSize")) ||
           message.contains(QStringLiteral("setPixelSize"));
}

void check_resources(QApplication& app) {
    for (const auto* path :
         {":/art/menu-board.png", ":/art/back.png", ":/art/play.png", ":/art/folder.png",
          ":/art/cloth.png", ":/art/pieces.png", ":/art/awards.png", ":/art/dice.png",
          ":/icons/app_icon.png", ":/icons/checkmark.png", ":/icons/chevron_down.png"}) {
        expect(!QPixmap(QString::fromLatin1(path)).isNull(), path);
    }

    // QSS 通过 resources.qrc 编进测试可执行文件，加载路径与产品一致。
    QFile style_file(QStringLiteral(":/style.qss"));
    const bool style_opened = style_file.open(QIODevice::ReadOnly | QIODevice::Text);
    expect(style_opened, "能读到 :/style.qss");
    if (style_opened) {
        app.setStyleSheet(QString::fromUtf8(style_file.readAll()));
    }
}

void check_algorithm_popup() {
    gui::SetupWidget setup;
    setup.show();
    QApplication::processEvents();

    auto* custom = test_support::find_button(setup, "自定义");
    if (!custom) {
        expect(false, "布阵页提供自定义对手");
        return;
    }
    custom->click();
    auto* combo = setup.findChild<QComboBox*>("algorithm");
    expect(combo != nullptr, "布阵页里有算法下拉框");
    if (combo != nullptr) {
        const QFont combo_font = combo->font();
        std::cout << "下拉框字体: pointSize=" << combo_font.pointSize()
                  << " pixelSize=" << combo_font.pixelSize() << '\n';
        expect(combo_font.pointSize() > 0, "算法下拉框的字体带点字号");
        expect(combo_font.pixelSize() <= 0, "算法下拉框的字体不带像素字号");

        combo->showPopup();
        expect(test_support::wait_until([&] { return combo->view()->isVisible(); }, 1000,
                                        "下拉列表可见"),
               "算法候选列表展开");
        combo->hidePopup();
        QApplication::processEvents();
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);

    check_resources(app);
    const QtMessageHandler previous_handler = qInstallMessageHandler(capture_message);
    check_algorithm_popup();
    qInstallMessageHandler(previous_handler);

    bool font_warning_seen = false;
    for (const QString& message : g_messages) {
        if (is_font_size_warning(message)) {
            font_warning_seen = true;
            std::cout << "捕获到字体警告: " << message.toStdString() << '\n';
        }
    }
    expect(!font_warning_seen, "展开算法下拉框不触发 QFont 字号警告");

    return test_support::finish();
}
