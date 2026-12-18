/// @file tests/support/test_directory.h
/// @brief 让直接启动的测试也只在自己的空目录中读写相对路径。

#pragma once

#include <filesystem>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>

namespace test_support {

/// @brief 单进程测试的工作目录。文件和数据库应在它之前析构。
class TestDirectory {
public:
    TestDirectory() {
        if (!std::filesystem::create_directory(path_)) {
            throw std::runtime_error("测试目录已存在，拒绝复用");
        }
        std::filesystem::current_path(path_);
    }

    ~TestDirectory() {
        std::error_code error;
        std::filesystem::current_path(original_, error);
        if (!error) {
            std::filesystem::remove_all(path_, error);
        }
    }

    TestDirectory(const TestDirectory&) = delete;
    TestDirectory& operator=(const TestDirectory&) = delete;

private:
    const std::filesystem::path original_ = std::filesystem::current_path();
    const std::filesystem::path path_ =
        original_ / ("einstein-test-" + std::to_string(std::random_device{}()));
};

}  // namespace test_support
