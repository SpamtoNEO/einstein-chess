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
    // QApplication 必须先于任何 QWidget 构造，argc/argv 交给 Qt 处理命令行参数。
    QApplication app(argc, argv);

    // 应用名与图标：任务栏、窗口标题栏与 Alt+Tab 都用它。图标来自 qrc 的 256×256 PNG，
    // Qt 按目标尺寸缩放，不需要另备多档尺寸。
    app.setApplicationName(QStringLiteral("爱因斯坦棋"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/app_icon.png")));

    // 全局字体基准：QSS 只覆盖字号与字重，字体族在这里定一次。
    // 没装 “Microsoft YaHei UI” 的系统由 Qt 自动回退到系统默认无衬线字体。
    app.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 10));
    // 切到 exe 目录：从 IDE 或快捷方式启动时 CWD 都不确定，不切的话相对路径的
    // kDefaultDbPath 会落到别处。代价是以启动目录为基准的相对路径全部失效。
    if (!QDir::setCurrent(QCoreApplication::applicationDirPath())) {
        // 切目录失败不阻断启动；相对路径会落在启动目录，后续存档路径可能因此变化。
        qWarning() << "切换工作目录失败:" << QCoreApplication::applicationDirPath();
    }

    // ":/style.qss" 是 qrc 里的资源路径，文件内容在编译期被打进二进制。
    QFile styleFile(":/style.qss");
    if (styleFile.open(QFile::ReadOnly | QFile::Text)) {
        // 整份表样式一次性挂到 QApplication 上，所有窗口与对话框自动继承。
        app.setStyleSheet(styleFile.readAll());
        styleFile.close();
        qDebug() << "QSS 加载成功";
    } else {
        // 样式失败不影响功能，界面退回 Qt 默认外观继续运行。
        qDebug() << "QSS 加载失败: 找不到 :/style.qss";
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
    gui::MainWindow w(nullptr, audio ? &*audio : nullptr);
    w.setWindowTitle(QStringLiteral("爱因斯坦棋"));
    w.show();
    return app.exec();
}
