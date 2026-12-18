/// @file src/ui/gui/main_gui.cpp
/// @brief 初始化 Qt、工作目录、主题和音频，启动主窗口。

#include <miniaudio.h>

#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QIcon>
#include <QScopeGuard>
#include <optional>

#include "main_window.h"
#include "services/audio_player.h"
#include "theme.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("爱因斯坦棋"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/app_icon.png")));

    gui::theme::apply(app);

    // 无论从 IDE 还是快捷方式启动，都在程序旁读写存档。
    if (!QDir::setCurrent(QCoreApplication::applicationDirPath())) {
        qWarning() << "切换工作目录失败:" << QCoreApplication::applicationDirPath();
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
