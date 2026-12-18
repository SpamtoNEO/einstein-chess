/// @file tests/cli/make_broken_save_db.cpp
/// @brief 为 CLI 构造缺列的存档表，检查读取失败后能否返回菜单。

#include <sqlite3.h>

#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: make_broken_save_db <database-path>\n";
        return 2;
    }

    const std::string database_path = argv[1];
    std::error_code error;
    if (std::filesystem::exists(std::filesystem::u8path(database_path), error) || error) {
        std::cerr << "无法确认路径可新建，拒绝修改数据库\n";
        return 1;
    }
    sqlite3* database = nullptr;
    if (sqlite3_open(database_path.c_str(), &database) != SQLITE_OK) {
        std::cerr << "无法打开数据库 " << database_path << ": "
                  << (database != nullptr ? sqlite3_errmsg(database) : "unknown error") << "\n";
        if (database != nullptr) {
            sqlite3_close(database);
        }
        return 1;
    }

    char* error_message = nullptr;
    const int result =
        sqlite3_exec(database, "CREATE TABLE saves(x TEXT)", nullptr, nullptr, &error_message);
    if (result != SQLITE_OK) {
        std::cerr << "无法创建损坏的 saves 表: "
                  << (error_message != nullptr ? error_message : "unknown error") << "\n";
        sqlite3_free(error_message);
        sqlite3_close(database);
        return 1;
    }

    sqlite3_close(database);
    return 0;
}
