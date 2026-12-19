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

constexpr int kSaveFormatVersion = 3;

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
    Statement(db, "PRAGMA user_version = " + std::to_string(kSaveFormatVersion)).step();
    transaction.commit();
}

std::optional<std::int64_t> find_id(Database& db, const std::string& name) {
    Statement query(db, "SELECT id FROM saves WHERE name = ?");
    query.bind(1, name);
    if (!query.step()) {
        return std::nullopt;
    }
    return query.column_int64(0);
}

void require_saveable(const core::Game& game) {
    if (game.get_state().phase == core::Phase::LayOut || game.roll_count() > core::kMaxRollCount) {
        throw std::invalid_argument("布阵未完成或掷骰次数超限，无法存档");
    }
    core::require_valid_state(game.get_state());
}

// 新建和覆盖的第一个参数分别是名称和 ID，其余字段相同。
void bind_game(Statement& header, const core::Game& game, const std::string& config) {
    const auto& start = game.start();
    header.bind(2, detail::encode_start(start.state));
    header.bind(3, start.rng.seed);
    header.bind(4, static_cast<std::int64_t>(start.rng.rolls));
    header.bind(5, config);
    header.bind(6, static_cast<std::int64_t>(game.history().size()));
    if (const auto dice = game.pending_dice()) {
        header.bind(7, *dice);
    } else {
        header.bind_null(7);
    }
}

void write_moves(Database& db, std::int64_t id, const std::vector<core::MoveRecord>& moves) {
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

// 调用方持有写事务。只更新原行，确认期间删除的存档不能被重新创建。
void update_game(Database& db, std::int64_t id, const core::Game& game, const std::string& config) {
    Statement update(db, R"(
        UPDATE saves SET timestamp = CURRENT_TIMESTAMP, start_info = ?2, seed = ?3,
            roll_count = ?4, opponent = ?5, move_count = ?6, pending_dice = ?7
        WHERE id = ?1 RETURNING id
    )");
    update.bind(1, id);
    bind_game(update, game, config);
    if (!update.step()) {
        throw std::runtime_error("原存档已不存在，请重新选择。");
    }
    update.step();
    Statement clear(db, "DELETE FROM moves WHERE save_id = ?");
    clear.bind(1, id);
    clear.step();
    write_moves(db, id, game.history());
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
    } else if (version != kSaveFormatVersion) {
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

CreateSaveResult SaveManager::try_create_save(const std::string& name, const core::Game& game,
                                              const ai::PlayerConfig& opponent) {
    return write_named(name, game, opponent, false);
}

void SaveManager::overwrite_save(std::int64_t id, const core::Game& game,
                                 const ai::PlayerConfig& opponent) {
    require_saveable(game);
    const auto config = detail::encode_opponent(opponent);
    ensure_schema();
    Transaction transaction(db_);
    update_game(db_, id, game, config);
    transaction.commit();
}

void SaveManager::quick_save(const core::Game& game, const ai::PlayerConfig& opponent) {
    write_named("autosave", game, opponent, true);
}

std::int64_t SaveManager::save_snapshot(const std::string& name, const core::GameSnapshot& snapshot,
                                        const ai::PlayerConfig& opponent) {
    return write_named(name, core::Game::replay(snapshot), opponent, true).entry.id;
}

CreateSaveResult SaveManager::write_named(const std::string& name, const core::Game& game,
                                          const ai::PlayerConfig& opponent, bool allow_overwrite) {
    const auto target = normalize_save_name(name);
    require_saveable(game);
    const auto config = detail::encode_opponent(opponent);
    ensure_schema();
    Transaction transaction(db_);
    // 旧库可能同时有 "A" 和 " A "，不能因去掉空格而改写另一份存档。
    if (name != target && find_id(db_, name)) {
        throw std::invalid_argument("旧存档名首尾有空格，请先在读取存档时重命名。");
    }
    if (const auto id = find_id(db_, target)) {
        if (allow_overwrite) {
            update_game(db_, *id, game, config);
        }
        transaction.commit();
        return {{*id, target}, false};
    }

    Statement insert(db_, R"(
        INSERT INTO saves (name, start_info, seed, roll_count, opponent, move_count, pending_dice)
        VALUES (?, ?, ?, ?, ?, ?, ?) RETURNING id
    )");
    insert.bind(1, target);
    bind_game(insert, game, config);
    if (!insert.step()) {
        throw std::runtime_error("没有写入存档");
    }
    const auto id = insert.column_int64(0);
    insert.step();
    write_moves(db_, id, game.history());
    transaction.commit();
    return {{id, target}, true};
}

std::optional<SavedGame> SaveManager::load_game(std::int64_t id) {
    ensure_schema();
    // 保持主查询在当前行，读取走子时两个查询使用同一份 SQLite 读快照。
    Statement header(db_, R"(
        SELECT start_info, seed, roll_count, opponent, move_count, pending_dice
        FROM saves WHERE id = ?
    )");
    header.bind(1, id);
    if (!header.step()) {
        return std::nullopt;
    }
    const auto seed = header.column_int64(1);
    const auto rolls = header.column_int64(2);
    if (seed < 0 || seed > std::numeric_limits<std::uint32_t>::max() || rolls < 0 ||
        rolls > static_cast<std::int64_t>(core::kMaxRollCount)) {
        throw std::runtime_error("存档的随机种子或已掷次数超出范围");
    }
    const core::GameSnapshot start{
        detail::decode_start(header.column_text(0)),
        {static_cast<std::uint32_t>(seed), static_cast<std::uint64_t>(rolls)}};
    auto opponent = detail::decode_opponent(header.column_text(3));
    const auto moves = read_moves(db_, id, header.column_int(4));
    std::optional<int> pending;
    if (!header.is_null(5)) {
        pending = header.column_int(5);
    }
    try {
        return SavedGame{core::Game::replay(start, moves, pending), std::move(opponent)};
    } catch (const std::invalid_argument& error) {
        throw std::runtime_error(std::string("存档重演失败，") + error.what());
    }
}

void SaveManager::rename_save(std::int64_t id, const std::string& new_name) {
    const auto target = normalize_save_name(new_name);
    ensure_schema();
    Statement rename(db_, R"(
        UPDATE saves SET name = ?1 WHERE id = ?2 AND
            NOT EXISTS(SELECT 1 FROM saves WHERE name = ?1 AND id != ?2)
        RETURNING id
    )");
    rename.bind(1, target);
    rename.bind(2, id);
    if (!rename.step()) {
        throw std::runtime_error("原存档不存在或新名称已被占用");
    }
    rename.step();
}

void SaveManager::delete_save(std::int64_t id) {
    ensure_schema();
    Statement remove(db_, "DELETE FROM saves WHERE id = ? RETURNING id");
    remove.bind(1, id);
    if (!remove.step()) {
        throw std::runtime_error("存档不存在");
    }
    remove.step();
}

std::vector<SaveEntry> SaveManager::list_saves() {
    ensure_schema();
    Statement rows(db_, "SELECT id, name FROM saves ORDER BY timestamp DESC, name ASC");
    std::vector<SaveEntry> saves;
    while (rows.step()) {
        auto name = rows.column_text(1);
        try {
            [[maybe_unused]] const auto ignored = normalize_save_name(name);
        } catch (const std::invalid_argument& error) {
            throw std::runtime_error(std::string("存档列表损坏，") + error.what());
        }
        saves.push_back({rows.column_int64(0), std::move(name)});
    }
    return saves;
}

}  // namespace storage
