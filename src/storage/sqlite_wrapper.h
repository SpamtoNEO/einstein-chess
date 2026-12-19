/// @file src/storage/sqlite_wrapper.h
/// @brief 用 RAII 管理 SQLite 连接、事务和预编译语句。

#pragma once

#include <cstdint>
#include <string>

// 只在实现文件中包含 sqlite3.h，使用存档接口的目标无需添加 SQLite 头文件路径。
struct sqlite3;
struct sqlite3_stmt;

namespace storage {

/// @brief 独占数据库连接。析构时调用 sqlite3_close_v2，未释放的语句会推迟实际关闭。
class Database {
public:
    /// @param db_path 数据库文件路径，文件不存在时自动创建。
    /// @throws std::runtime_error 打开数据库失败。
    explicit Database(const std::string& db_path);
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    /// 移动后源对象的句柄置空，析构时不会重复关闭。
    Database(Database&& other) noexcept;
    Database& operator=(Database&& other) noexcept;

    /// 返回裸句柄，仅借用，不转移所有权。
    [[nodiscard]] sqlite3* get() const;

private:
    sqlite3* db_ = nullptr;
};

/// @brief 事务离开作用域时若尚未提交，析构函数会尝试回滚。
class Transaction {
public:
    /// @pre 连接在事务期间保持有效，不可移走。
    /// @throws std::runtime_error 无法以 BEGIN IMMEDIATE 开启写事务。
    explicit Transaction(Database& db);
    ~Transaction();
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

    /// @throws std::runtime_error 提交失败，析构时仍会尝试回滚。
    void commit();

private:
    Database& db_;
    bool committed_ = false;
};

/// @brief 独占预编译语句，析构时释放。绑定、执行和重置失败均抛出 std::runtime_error。
class Statement {
public:
    /// @throws std::runtime_error SQL 语句预编译失败。
    Statement(Database& db, const std::string& sql);
    ~Statement();

    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    Statement(Statement&& other) noexcept;
    Statement& operator=(Statement&& other) noexcept;

    /// 参数编号从 1 开始。绑定失败在本次调用中报告。
    void bind(int index, std::int64_t value);
    void bind_null(int index);
    /// SQLite 复制字符串，调用后即可释放原字符串。
    void bind(int index, const std::string& value);

    /// @return 取到一行返回 true，执行完毕返回 false。
    bool step();

    /// @brief 让语句可以重新执行。未重新绑定的参数会保留上一次的值。
    void reset();

    /// @pre 在 step() 返回 true 后读取当前行，列号从 0 开始。
    /// @throws std::runtime_error column_* 读取失败、类型不符或整数越界。
    [[nodiscard]] bool is_null(int col) const;
    [[nodiscard]] std::int64_t column_int64(int col) const;
    [[nodiscard]] int column_int(int col) const;
    [[nodiscard]] std::string column_text(int col) const;

private:
    sqlite3_stmt* stmt_ = nullptr;
};

}  // namespace storage
