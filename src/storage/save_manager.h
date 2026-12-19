/// @file src/storage/save_manager.h
/// @brief SQLite 对局存档与走子记录的管理。

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ai/config.h"
#include "core/game.h"
#include "sqlite_wrapper.h"

namespace storage {

/// @brief 同一存档库内，改名或覆盖后仍用原 ID 标识该对局。
struct SaveEntry {
    std::int64_t id;
    std::string name;
};

/// @brief 新建成功时返回新记录，重名时返回需要玩家确认的原记录。
struct CreateSaveResult {
    SaveEntry entry;
    bool created;
};

/// @brief 一份对局和对应的电脑配置。读档时已经校验并重演完全部记录。
struct SavedGame {
    core::Game game;
    ai::PlayerConfig opponent;
};

/// 默认存档路径。GUI 相对可执行文件目录解析，CLI 相对启动目录解析。
constexpr std::string_view kDefaultDbPath = "einstein_save.db";

/// 现场快照每次覆盖同一个槽位。
constexpr std::string_view kSceneSlot = "scene";

/// GUI 自动现场快照的默认数据库文件名，与用户存档分开存放。
constexpr std::string_view kDefaultSceneDbPath = "einstein_scene.db";

/// @brief 去掉新存档名或改名输入两端的空格，保留中间的空格。
/// @throws std::invalid_argument 名称为空、过长、含控制字符或不是有效的 UTF-8。
[[nodiscard]] std::string normalize_save_name(std::string_view input);

/// @brief 构造时打开数据库，首次操作时建表或校验已有结构。
/// @note 名称用于新建和查重。操作已有存档时使用本库列表或重名检查返回的 ID。
/// @throws std::invalid_argument 传入的存档名不合法。
/// @throws std::runtime_error 库结构不兼容或数据库操作失败。
class SaveManager {
public:
    /// @param db_path 数据库文件路径，文件不存在时自动创建。
    /// @throws std::runtime_error 打开数据库或启用外键失败。
    explicit SaveManager(std::string_view db_path);

    /// @brief 仅新建存档。重名时 created 为 false，原对局和历史均未修改。
    /// @throws std::invalid_argument 局面不可保存、对手配置无效或旧档需先改名。
    [[nodiscard]] CreateSaveResult try_create_save(const std::string& name, const core::Game& game,
                                                   const ai::PlayerConfig& opponent);

    /// @brief 玩家确认后覆盖指定的存档。保留名称和 ID，失败时旧档不变。
    /// @throws std::runtime_error 原存档已被删除，即使有同名新档也拒绝覆盖。
    /// @throws std::invalid_argument 局面不可保存或对手配置无效。
    void overwrite_save(std::int64_t id, const core::Game& game, const ai::PlayerConfig& opponent);

    /// @brief 快速保存到固定槽位 autosave，已有记录直接更新。
    /// @throws std::invalid_argument 局面不可保存或对手配置无效。
    void quick_save(const core::Game& game, const ai::PlayerConfig& opponent);

    /// @brief 用快照作为起点，覆盖同名存档，不保留此前走子。
    /// @return 快照的存档 ID。
    /// @throws std::invalid_argument 快照无法重演、对手配置无效或旧档需先改名。
    std::int64_t save_snapshot(const std::string& name, const core::GameSnapshot& snapshot,
                               const ai::PlayerConfig& opponent);

    /// @brief 读档并重演全部走子。找不到指定 ID 时返回 std::nullopt。
    /// @throws std::runtime_error 存档字段损坏或走子记录无法重演。
    [[nodiscard]] std::optional<SavedGame> load_game(std::int64_t id);

    /// @brief 按保存时间从新到旧列出存档，同一秒按名称升序。空库返回空列表。
    /// @throws std::runtime_error 库中有不合法的存档名。
    [[nodiscard]] std::vector<SaveEntry> list_saves();

    /// @brief 重命名保留原存档的 ID、保存时间和走子记录。
    /// @throws std::runtime_error 原存档不存在或新名被其他存档占用。
    void rename_save(std::int64_t id, const std::string& new_name);

    /// @brief 同时删除存档和关联的走子记录。
    /// @throws std::runtime_error 指定的存档不存在。
    void delete_save(std::int64_t id);

private:
    void ensure_schema();
    CreateSaveResult write_named(const std::string& name, const core::Game& game,
                                 const ai::PlayerConfig& opponent, bool allow_overwrite);

    Database db_;
    bool schema_checked_ = false;
};

}  // namespace storage
