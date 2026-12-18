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

/// @brief 执行开局动作，把异常转交给错误处理函数，避免穿出 Qt 事件循环。
///
/// 主窗口的开局流程会创建对局、切换页面；对局构造失败必须留在布阵页。
/// 这个边界单独抽出来，测试可以直接注入抛异常的动作，不必打开模态对话框。
/// @param start 开局动作；抛异常时不会继续执行后续页面切换
/// @param on_error 接收 UTF-8 错误文案；未知异常给通用文案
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
