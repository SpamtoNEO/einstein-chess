/// @file src/storage/sqlite_wrapper.cpp
/// @brief 句柄生命周期与返回码检查；所有失败路径都转成异常。
///
/// C API 的返回码不经调用方逐层传递：打开、预编译、绑定、执行四类失败都在
/// 发生处抛出，业务代码只处理成功路径。

#include "sqlite_wrapper.h"

#include <sqlite3.h>

#include <limits>
#include <stdexcept>
#include <string>

namespace storage {

namespace {

// 统一检查 sqlite3_bind_* 的返回码。绑定失败通常意味着参数下标越界、内存
// 不足或语句已失效；不在这里暴露，错误会拖到 step 阶段并伪装成别的故障。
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
    // 用 close_v2：还有未 finalize 的语句时把连接转成 zombie，等最后一条语句释放后
    // 自动关闭。sqlite3_close 在这种情况下返回 SQLITE_BUSY 并把连接留在打开状态，
    // 返回值一丢就是静默泄漏。
    if (db_ != nullptr) {
        sqlite3_close_v2(db_);
        db_ = nullptr;
    }
}

// 移动语义都是“接管指针 + 源对象置空”，源对象析构时不会关闭已转移的连接。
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
    // SQLITE_TRANSIENT：让 SQLite 立即拷贝字符串内容。
    // 不用 SQLITE_STATIC，是因为调用方的 value 可能先于语句失效。
    // 长度显式传 value.size() 而不是 -1：-1 会让 SQLite 在第一个 NUL 处截断，
    // 存档名或路径里混入 '\0' 时会静默丢掉后半段。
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
    // 按列长度取，而不是按 C 字符串：列值里混入 '\0' 时后半段不该被静默丢掉。
    const int bytes = sqlite3_column_bytes(stmt_, col);
    return std::string(reinterpret_cast<const char*>(text), static_cast<std::size_t>(bytes));
}

}  // namespace storage
