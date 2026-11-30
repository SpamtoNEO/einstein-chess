/// @file tests/gui_start_guard_test.cpp
/// @brief 验证主窗口开局异常边界：异常不穿出事件循环，错误文案交给界面处理。
///
/// 不打开布阵对话框，直接注入会抛异常的开局动作；覆盖标准异常与未知异常。
/// 对话框到对局页的连接属于界面装配，由主窗口代码直接复用同一个边界函数。

#include <QString>
#include <cstdio>
#include <stdexcept>

#include "main_window.h"
#include "test_support.h"

using test_support::expect;

int main() {
    bool started = false;
    QString error;
    gui::run_guarded_start([&]() { started = true; },
                           [&](const QString& message) { error = message; });
    expect(started, "正常开局应执行动作");
    expect(error.isEmpty(), "正常开局不应报告错误");

    bool reached_throw = false;
    error.clear();
    gui::run_guarded_start(
        [&]() {
            reached_throw = true;
            throw std::runtime_error("布阵不合法");
        },
        [&](const QString& message) { error = message; });
    expect(reached_throw, "异常动作应执行到抛异常处");
    expect(error == QString::fromUtf8("布阵不合法"), "标准异常应转成界面文案");

    error.clear();
    gui::run_guarded_start([]() { throw 42; }, [&](const QString& message) { error = message; });
    expect(error == QString::fromUtf8("未知错误"), "未知异常应有兜底文案");

    std::puts("通过 开局异常边界");
    return 0;
}
