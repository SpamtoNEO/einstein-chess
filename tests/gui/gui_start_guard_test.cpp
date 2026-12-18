/// @file tests/gui/gui_start_guard_test.cpp
/// @brief 验证开局失败时标准异常和未知异常都在界面层处理。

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
    expect(error == QStringLiteral("布阵不合法"), "标准异常应转成界面文案");

    error.clear();
    gui::run_guarded_start([]() { throw 42; }, [&](const QString& message) { error = message; });
    expect(error == QStringLiteral("未知错误"), "未知异常应有兜底文案");

    return test_support::finish();
}
