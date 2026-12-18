/// @file src/ui/gui/main_gui.cpp
/// @brief GUI 程序入口：建 QApplication、切工作目录、加载 QSS，再显示主窗口。
///
/// 与 CLI 的两点差异：工作目录固定到 exe 目录，存档库因此总落在 exe 旁边；
/// QSS 从 qrc 读取，读失败只打日志、不阻断启动。

#include <miniaudio.h>

#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFont>
#include <QIcon>
#include <QScopeGuard>
#include <optional>

#include "main_window.h"
#include "services/audio_player.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("爱因斯坦棋"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/app_icon.png")));

    app.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 10));

    // 无论从 IDE 还是快捷方式启动，都在程序旁读写存档。
    if (!QDir::setCurrent(QCoreApplication::applicationDirPath())) {
        qWarning() << "切换工作目录失败:" << QCoreApplication::applicationDirPath();
    }

    QFile style_file(QStringLiteral(":/style.qss"));
    if (style_file.open(QFile::ReadOnly | QFile::Text)) {
        app.setStyleSheet(QString::fromUtf8(style_file.readAll()));
    } else {
        qWarning() << "QSS 加载失败" << style_file.errorString();
    }

    // 窗口先销毁，再释放音轨，最后关闭设备。没有音频设备也能正常开局。
    ma_engine engine;
    const auto result = ma_engine_init(nullptr, &engine);
    const auto close_engine = qScopeGuard([&]() {
        if (result == MA_SUCCESS) {
            ma_engine_uninit(&engine);
        }
    });
    std::optional<gui::AudioPlayer> audio;
    if (result == MA_SUCCESS) {
        audio.emplace(engine);
    } else {
        qWarning() << "无法启动音频设备" << ma_result_description(result);
    }
    gui::MainWindow window(nullptr, audio ? &*audio : nullptr);
    window.setWindowTitle(app.applicationName());
    window.showFullScreen();
    return app.exec();
}
