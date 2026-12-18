/// @file src/ui/gui/main_window.h
/// @brief 主窗口：用页面栈在主页、布阵和对局之间切换。

#pragma once

#include <QString>
#include <QWidget>
#include <exception>
#include <functional>

class QAction;

namespace gui {

class AudioPlayer;

/// @brief 捕获开局异常并交给界面提示，避免异常离开 Qt 事件回调。
/// @param on_error 接收错误消息，无法识别的异常使用通用提示。
inline void run_guarded_start(const std::function<void()>& start,
                              const std::function<void(const QString&)>& on_error) {
    try {
        start();
    } catch (const std::exception& error) {
        on_error(QString::fromUtf8(error.what()));
    } catch (...) {
        on_error(QStringLiteral("未知错误"));
    }
}

/// @brief 应用主窗口，三个页面常驻同一窗口。
class MainWindow : public QWidget {
    Q_OBJECT
public:
    /// @brief 播放器由调用方持有，须在窗口关闭后销毁。未提供时仍可正常下棋。
    explicit MainWindow(QWidget* parent = nullptr, AudioPlayer* audio = nullptr);

protected:
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QAction* display_;
    AudioPlayer* audio_;
};

}  // namespace gui
