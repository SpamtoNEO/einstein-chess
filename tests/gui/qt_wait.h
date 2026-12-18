/// @file tests/gui/qt_wait.h
/// @brief 在 Qt 事件循环中轮询界面状态，让定时器和动画在等待期间继续推进。
/// @pre 调用前已创建 QCoreApplication。

#pragma once

#include <QEventLoop>
#include <QTimer>
#include <chrono>
#include <functional>
#include <iostream>
#include <string_view>

namespace test_support {

/// @brief 运行局部事件循环，经过指定毫秒数后请求退出。
inline void spin_events(int milliseconds) {
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

/// @brief 等待目标条件成立。超时打印 what 并返回 false。
inline bool wait_until(const std::function<bool()>& predicate, int timeout_ms,
                       std::string_view what) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (true) {
        if (predicate()) {
            return true;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            std::cout << "超时: " << what << "（已等待 " << timeout_ms << " ms）\n";
            return false;
        }
        spin_events(5);
    }
}

/// @brief 在观察期内和截止时检查条件。检测到条件成立时打印 what 并返回 false。
/// @note 验证短暂事件时应传入事件计数等可保留的状态，避免错过两次轮询之间的变化。
inline bool expect_remains_false(const std::function<bool()>& predicate, int duration_ms,
                                 std::string_view what) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(duration_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) {
            std::cout << "意外: " << what << " 在 " << duration_ms << " ms 内发生了\n";
            return false;
        }
        spin_events(5);
    }
    if (predicate()) {
        std::cout << "意外: " << what << " 恰好在 " << duration_ms << " ms 的边界发生\n";
        return false;
    }
    return true;
}

}  // namespace test_support
