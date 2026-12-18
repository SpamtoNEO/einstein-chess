/// @file src/storage/save_manager.cpp
/// @brief 用存档主表和有序走子记录保存一局棋。

#include "save_manager.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>

#include "core/validation.h"
#include "save_codec.h"

namespace storage {
namespace {

constexpr int kSchemaVersion = 2;

void create_schema(Database& db) {
    Transaction transaction(db);
    // 只在空库中建表。旧结构和缺表的库都不能被当成全新存档库。
    Statement tables(db, "SELECT 1 FROM sqlite_schema WHERE type='table' LIMIT 1");
    if (tables.step()) {
        throw std::runtime_error("存档库结构不匹配，请使用新的数据库文件");
    }
    Statement(db, R"(
        CREATE TABLE saves (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            name TEXT NOT NULL UNIQUE,
            timestamp TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
            start_info TEXT NOT NULL,
            seed INTEGER NOT NULL,
            roll_count INTEGER NOT NULL,
            opponent TEXT NOT NULL,
            move_count INTEGER NOT NULL,
            pending_dice INTEGER
        ) STRICT
    )")
        .step();
    Statement(db, R"(
        CREATE TABLE moves (
            save_id INTEGER NOT NULL REFERENCES saves(id) ON DELETE CASCADE,
            ply INTEGER NOT NULL,
            dice INTEGER NOT NULL,
            from_row INTEGER NOT NULL,
            from_col INTEGER NOT NULL,
            to_row INTEGER NOT NULL,
            to_col INTEGER NOT NULL,
            PRIMARY KEY (save_id, ply)
        ) STRICT
    )")
        .step();
    Statement(db, "PRAGMA user_version = " + std::to_string(kSchemaVersion)).step();
    transaction.commit();
}

std::int64_t write_header(Database& db, const std::string& name, const core::Game& game,
                          const std::string& opponent) {
    // 原地更新保留存档 ID。不能用 REPLACE，后者会先删除旧行再分配新 ID。
    Statement header(db, R"(
        INSERT INTO saves (name, start_info, seed, roll_count, opponent, move_count, pending_dice)
        VALUES (?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(name) DO UPDATE SET
            timestamp = CURRENT_TIMESTAMP, start_info = excluded.start_info,
            seed = excluded.seed, roll_count = excluded.roll_count, opponent = excluded.opponent,
            move_count = excluded.move_count, pending_dice = excluded.pending_dice
        RETURNING id
    )");
    const auto& start = game.start();
    header.bind(1, name);
    header.bind(2, detail::encode_start(start.state));
    header.bind(3, start.rng.seed);
    header.bind(4, static_cast<std::int64_t>(start.rng.rolls));
    header.bind(5, opponent);
    header.bind(6, static_cast<std::int64_t>(game.history().size()));
    if (const auto dice = game.pending_dice()) {
        header.bind(7, *dice);
    } else {
        header.bind_null(7);
    }
    if (!header.step()) {
        throw std::runtime_error("没有写入存档");
    }
    const auto id = header.column_int64(0);
    if (header.step()) {
        throw std::runtime_error("存档名不唯一");
    }
    return id;
}

void write_moves(Database& db, std::int64_t id, const std::vector<core::MoveRecord>& moves) {
    Statement clear(db, "DELETE FROM moves WHERE save_id = ?");
    clear.bind(1, id);
    clear.step();
    if (moves.empty()) {
        return;
    }
    Statement insert(db, R"(
        INSERT INTO moves (save_id, ply, dice, from_row, from_col, to_row, to_col)
        VALUES (?, ?, ?, ?, ?, ?, ?)
    )");
    int ply = 0;
    for (const auto& record : moves) {
        insert.bind(1, id);
        insert.bind(2, ++ply);
        insert.bind(3, record.dice);
        insert.bind(4, static_cast<int>(record.move.from.x));
        insert.bind(5, static_cast<int>(record.move.from.y));
        insert.bind(6, static_cast<int>(record.move.to.x));
        insert.bind(7, static_cast<int>(record.move.to.y));
        insert.step();
        insert.reset();
    }
}

std::size_t coordinate(const Statement& row, int column) {
    const int value = row.column_int(column);
    if (value < 0 || value >= static_cast<int>(core::Board::kSize)) {
        throw std::runtime_error("走子记录坐标越界");
    }
    return static_cast<std::size_t>(value);
}

std::vector<core::MoveRecord> read_moves(Database& db, std::int64_t id, int count) {
    if (count < 0 || count > static_cast<int>(core::kMaxMoves)) {
        throw std::runtime_error("存档手数超出范围");
    }
    Statement rows(db, R"(
        SELECT ply, dice, from_row, from_col, to_row, to_col
        FROM moves WHERE save_id = ? ORDER BY ply
    )");
    rows.bind(1, id);
    std::vector<core::MoveRecord> moves;
    moves.reserve(static_cast<std::size_t>(count));
    for (int ply = 1; ply <= count; ++ply) {
        if (!rows.step() || rows.column_int(0) != ply) {
            throw std::runtime_error("走子记录缺少第 " + std::to_string(ply) + " 手");
        }
        const core::Move move{{coordinate(rows, 2), coordinate(rows, 3)},
                              {coordinate(rows, 4), coordinate(rows, 5)}};
        moves.push_back({rows.column_int(1), move});
    }
    if (rows.step()) {
        throw std::runtime_error("走子记录超过存档手数");
    }
    return moves;
}

}  // namespace

SaveManager::SaveManager(std::string_view db_path) : db_(std::string(db_path)) {
    // 与另一个窗口同时写库时短暂等候，避免让界面长期卡在锁上。
    Statement(db_, "PRAGMA busy_timeout = 100").step();
    // SQLite 的外键开关属于连接，重新打开存档也要启用。
    Statement(db_, "PRAGMA foreign_keys = ON").step();
}

void SaveManager::ensure_schema() {
    if (schema_checked_) {
        return;
    }
    int version = 0;
    {
        Statement query(db_, "PRAGMA user_version");
        if (query.step()) {
            version = query.column_int(0);
        }
    }
    if (version == 0) {
        create_schema(db_);
    } else if (version != kSchemaVersion) {
        throw std::runtime_error("存档库格式不兼容，请保留原文件并使用新库");
    }
    // 即使表被手动修改，也要在操作列表或覆盖存档前识别缺列和级联关系丢失。
    Statement(db_,
              "SELECT id,name,timestamp,start_info,seed,roll_count,opponent,move_count,"
              "pending_dice FROM saves LIMIT 0")
        .step();
    Statement(db_, "SELECT save_id,ply,dice,from_row,from_col,to_row,to_col FROM moves LIMIT 0")
        .step();
    Statement key(db_, "PRAGMA foreign_key_list(moves)");
    if (!key.step() || key.column_text(2) != "saves" || key.column_text(3) != "save_id" ||
        key.column_text(4) != "id" || key.column_text(6) != "CASCADE") {
        throw std::runtime_error("走子记录与存档之间的外键不匹配");
    }
    schema_checked_ = true;
}

bool SaveManager::try_create_save(const std::string& name, const core::Game& game,
                                  const ai::PlayerConfig& opponent) {
    return write_game(name, game, opponent, false);
}

void SaveManager::save_game(const std::string& name, const core::Game& game,
                            const ai::PlayerConfig& opponent) {
    write_game(name, game, opponent, true);
}

bool SaveManager::write_game(const std::string& name, const core::Game& game,
                             const ai::PlayerConfig& opponent, bool allow_overwrite) {
    const auto target = normalize_save_name(name);
    if (game.get_state().phase == core::Phase::LayOut || game.roll_count() > core::kMaxRollCount) {
        throw std::invalid_argument("布阵未完成或掷骰次数超限，无法存档");
    }
    core::require_valid_state(game.get_state());
    const auto config = detail::encode_opponent(opponent);
    ensure_schema();
    Transaction transaction(db_);
    // BEGIN IMMEDIATE 保证查重和写入之间没有其他写者。冲突时先退出事务，再由界面询问。
    const auto exists = [&](const std::string& key) {
        Statement existing(db_, "SELECT 1 FROM saves WHERE name = ?");
        existing.bind(1, key);
        return existing.step();
    };
    // 旧库可能同时有 "A" 和 " A "。用户选中后者时不能改写前者。
    if (name != target && exists(name)) {
        throw std::invalid_argument("旧存档名首尾有空格，请先在读取存档时重命名。");
    }
    if (!allow_overwrite && exists(target)) {
        return false;
    }
    const auto id = write_header(db_, target, game, config);
    write_moves(db_, id, game.history());
    transaction.commit();
    return true;
}

void SaveManager::save_snapshot(const std::string& name, const core::GameSnapshot& snapshot,
                                const ai::PlayerConfig& opponent) {
    save_game(name, core::Game::replay(snapshot), opponent);
}

std::optional<SavedGame> SaveManager::load_game(const std::string& name) {
    // 操作既有槽位时按原名匹配，旧库可能同时有 "A" 和 " A "。
    [[maybe_unused]] const auto ignored = normalize_save_name(name);
    ensure_schema();
    // 保持主查询在当前行，读取走子时两个查询使用同一份 SQLite 读快照。
    Statement header(db_, R"(
        SELECT id, start_info, seed, roll_count, opponent, move_count, pending_dice
        FROM saves WHERE name = ?
    )");
    header.bind(1, name);
    if (!header.step()) {
        return std::nullopt;
    }
    const auto seed = header.column_int64(2);
    const auto rolls = header.column_int64(3);
    if (seed < 0 || seed > std::numeric_limits<std::uint32_t>::max() || rolls < 0 ||
        rolls > static_cast<std::int64_t>(core::kMaxRollCount)) {
        throw std::runtime_error("存档的随机种子或已掷次数超出范围");
    }
    const core::GameSnapshot start{
        detail::decode_start(header.column_text(1)),
        {static_cast<std::uint32_t>(seed), static_cast<std::uint64_t>(rolls)}};
    auto opponent = detail::decode_opponent(header.column_text(4));
    const auto moves = read_moves(db_, header.column_int64(0), header.column_int(5));
    std::optional<int> pending;
    if (!header.is_null(6)) {
        pending = header.column_int(6);
    }
    try {
        return SavedGame{core::Game::replay(start, moves, pending), std::move(opponent)};
    } catch (const std::invalid_argument& error) {
        throw std::runtime_error(std::string("存档重演失败，") + error.what());
    }
}

void SaveManager::rename_save(const std::string& name, const std::string& new_name) {
    [[maybe_unused]] const auto ignored = normalize_save_name(name);
    const auto target = normalize_save_name(new_name);
    ensure_schema();
    Statement rename(db_, R"(
        UPDATE saves SET name = ?1 WHERE name = ?2 AND
            NOT EXISTS(SELECT 1 FROM saves WHERE name = ?1 AND name != ?2)
        RETURNING id
    )");
    rename.bind(1, target);
    rename.bind(2, name);
    if (!rename.step()) {
        throw std::runtime_error("原存档不存在或新名称已被占用");
    }
    rename.step();
}

void SaveManager::delete_save(const std::string& name) {
    [[maybe_unused]] const auto ignored = normalize_save_name(name);
    ensure_schema();
    Statement remove(db_, "DELETE FROM saves WHERE name = ? RETURNING id");
    remove.bind(1, name);
    if (!remove.step()) {
        throw std::runtime_error("存档不存在");
    }
    remove.step();
}

std::vector<std::string> SaveManager::list_saves() {
    ensure_schema();
    Statement rows(db_, "SELECT name FROM saves ORDER BY timestamp DESC, name ASC");
    std::vector<std::string> names;
    while (rows.step()) {
        auto name = rows.column_text(0);
        try {
            [[maybe_unused]] const auto ignored = normalize_save_name(name);
        } catch (const std::invalid_argument& error) {
            throw std::runtime_error(std::string("存档列表损坏，") + error.what());
        }
        names.push_back(std::move(name));
    }
    return names;
}

}  // namespace storage
