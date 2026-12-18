/// @file src/storage/sqlite_wrapper.cpp
/// @brief 管理 SQLite 句柄，并把打开、预编译、绑定和执行错误转成异常。

#include "sqlite_wrapper.h"

#include <sqlite3.h>

#include <limits>
#include <stdexcept>
#include <string>

namespace storage {

namespace {

// 绑定时立即报告出错的参数操作，避免到执行语句时才发现数据不完整。
void check_bind(int rc, sqlite3_stmt* stmt) {
    if (rc != SQLITE_OK) {
        throw std::runtime_error("绑定参数失败: " +
                                 std::string(sqlite3_errmsg(sqlite3_db_handle(stmt))));
    }
}

}  // namespace

Database::Database(const std::string& db_path) {
    // sqlite3_open 失败时也可能分配了句柄，必须 close 再抛，否则泄漏。
    int rc = sqlite3_open(db_path.c_str(), &db_);
    if (rc != SQLITE_OK) {
        std::string err_msg = sqlite3_errmsg(db_);
        sqlite3_close_v2(db_);
        db_ = nullptr;
        throw std::runtime_error("打开数据库失败: " + err_msg);
    }
}

Database::~Database() {
    // 仍有语句未释放时，close_v2 会将关闭连接推迟到最后一条语句释放。
    if (db_ != nullptr) {
        sqlite3_close_v2(db_);
        db_ = nullptr;
    }
}

Database::Database(Database&& other) noexcept : db_(other.db_) {
    other.db_ = nullptr;
}

Database& Database::operator=(Database&& other) noexcept {
    if (this != &other) {
        // 先释放自己持有的连接，否则被覆盖后泄漏；语句若还活着由 close_v2 延后关闭。
        if (db_ != nullptr) {
            sqlite3_close_v2(db_);
        }
        db_ = other.db_;
        other.db_ = nullptr;
    }
    return *this;
}

sqlite3* Database::get() const {
    return db_;
}

Transaction::Transaction(Database& db) : db_(db) {
    Statement(db_, "BEGIN IMMEDIATE").step();
}

Transaction::~Transaction() {
    if (!committed_) {
        // 回滚时保留触发异常的原始错误，析构函数不能再抛异常。
        sqlite3_exec(db_.get(), "ROLLBACK", nullptr, nullptr, nullptr);
    }
}

void Transaction::commit() {
    Statement(db_, "COMMIT").step();
    committed_ = true;
}

Statement::Statement(Database& db, const std::string& sql) {
    // nByte = -1：sql 以 NUL 结尾；末尾输出参数（未编译的尾巴）本项目用不到，传 nullptr。
    int rc = sqlite3_prepare_v2(db.get(), sql.c_str(), -1, &stmt_, nullptr);
    if (rc != SQLITE_OK) {
        throw std::runtime_error("准备语句失败: " + std::string(sqlite3_errmsg(db.get())));
    }
}

Statement::~Statement() {
    if (stmt_ != nullptr) {
        sqlite3_finalize(stmt_);
        stmt_ = nullptr;
    }
}

Statement::Statement(Statement&& other) noexcept : stmt_(other.stmt_) {
    other.stmt_ = nullptr;
}

Statement& Statement::operator=(Statement&& other) noexcept {
    if (this != &other) {
        if (stmt_ != nullptr) {
            sqlite3_finalize(stmt_);
        }
        stmt_ = other.stmt_;
        other.stmt_ = nullptr;
    }
    return *this;
}

void Statement::bind(int index, std::int64_t value) {
    check_bind(sqlite3_bind_int64(stmt_, index, value), stmt_);
}

void Statement::bind_null(int index) {
    check_bind(sqlite3_bind_null(stmt_, index), stmt_);
}

void Statement::bind(int index, const std::string& value) {
    // 绑定时复制文本，调用方随后即可释放缓冲区。显式传长度以保留内嵌的空字符。
    check_bind(sqlite3_bind_text(stmt_, index, value.data(), static_cast<int>(value.size()),
                                 SQLITE_TRANSIENT),
               stmt_);
}

bool Statement::step() {
    int rc = sqlite3_step(stmt_);
    if (rc == SQLITE_ROW) {
        return true;
    } else if (rc == SQLITE_DONE) {
        return false;
    } else {
        // 其余返回码（约束冲突、IO 错误等）统一抛成异常，
        // 调用方不必逐个检查 C 风格返回码。
        throw std::runtime_error("执行语句失败: " +
                                 std::string(sqlite3_errmsg(sqlite3_db_handle(stmt_))));
    }
}

void Statement::reset() {
    if (sqlite3_reset(stmt_) != SQLITE_OK) {
        throw std::runtime_error("无法重置 SQLite 语句");
    }
}

bool Statement::is_null(int col) const {
    return sqlite3_column_type(stmt_, col) == SQLITE_NULL;
}

std::int64_t Statement::column_int64(int col) const {
    if (sqlite3_column_type(stmt_, col) != SQLITE_INTEGER) {
        throw std::runtime_error("存档中应为整数的字段类型有误");
    }
    return sqlite3_column_int64(stmt_, col);
}

int Statement::column_int(int col) const {
    const auto value = column_int64(col);
    if (value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max()) {
        throw std::runtime_error("存档整数超出范围");
    }
    return static_cast<int>(value);
}

std::string Statement::column_text(int col) const {
    if (sqlite3_column_type(stmt_, col) != SQLITE_TEXT) {
        throw std::runtime_error("存档中应为文本的字段类型有误");
    }
    const unsigned char* text = sqlite3_column_text(stmt_, col);
    if (text == nullptr) {
        throw std::runtime_error("无法读取存档文本");
    }
    // 与绑定时一致，按实际字节数保留完整内容。
    const int bytes = sqlite3_column_bytes(stmt_, col);
    return std::string(reinterpret_cast<const char*>(text), static_cast<std::size_t>(bytes));
}

}  // namespace storage
