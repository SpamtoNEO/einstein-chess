/// @file tests/storage/storage_bind_test.cpp
/// @brief 检查存档使用的整数与文本绑定，越界参数必须在执行前报错。

#include <stdexcept>
#include <string>

#include "storage/sqlite_wrapper.h"
#include "test_support.h"

using test_support::expect;

namespace {

constexpr const char* kInsert = "INSERT INTO sample (i, t) VALUES (?, ?);";

template <typename T>
bool rejects_index(storage::Database& db, int index, const T& value) {
    storage::Statement stmt(db, kInsert);
    try {
        stmt.bind(index, value);
    } catch (const std::runtime_error& error) {
        return std::string(error.what()).find("绑定参数失败") != std::string::npos;
    }
    return false;
}

}  // namespace

int main() {
    storage::Database db(":memory:");
    storage::Statement(db, "CREATE TABLE sample (i INTEGER, t TEXT);").step();

    for (int index : {0, 3}) {
        expect(rejects_index(db, index, 7), "整数绑定拒绝越界下标");
        expect(rejects_index(db, index, std::string("x")), "文本绑定拒绝越界下标");
    }

    // 绑定出错后，连接仍可写入。文本中的空字节也必须保留。
    const std::string text("a\0b", 3);
    storage::Statement insert(db, kInsert);
    insert.bind(1, 42);
    insert.bind(2, text);
    expect(!insert.step(), "合法绑定可以执行到完成");

    storage::Statement rows(db, "SELECT i, t FROM sample;");
    expect(rows.step() && rows.column_int(0) == 42 && rows.column_text(1) == text,
           "整数与文本完整写回");
    expect(!rows.step(), "只有成功执行的语句写入一行");

    insert.reset();
    insert.bind(1, 43);
    expect(!insert.step(), "重置后可以再次执行");
    storage::Statement reused(db, "SELECT t FROM sample WHERE i = 43;");
    expect(reused.step() && reused.column_text(0) == text, "重置保留未重新绑定的参数");
    return test_support::finish();
}
