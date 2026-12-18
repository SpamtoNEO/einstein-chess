/// @file src/storage/save_manager.h
/// @brief SQLite 对局存档与走子记录的管理。

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ai/config.h"
#include "core/game.h"
#include "sqlite_wrapper.h"

namespace storage {

/// @brief 一份对局和对应的电脑配置。读档时已经校验并重演完全部记录。
struct SavedGame {
    core::Game game;
    ai::PlayerConfig opponent;
};

/// 默认数据库文件名。是相对路径，实际位置取决于进程的当前工作目录
/// （GUI 启动时会把工作目录切到 exe 所在目录，CLI 则跟随启动目录）。
constexpr std::string_view kDefaultDbPath = "einstein_save.db";

/// GUI 自动现场快照的固定槽位名。快照文件与用户存档分开，槽位名固定，每次覆盖。
constexpr std::string_view kSceneSlot = "scene";

/// GUI 自动现场快照的默认数据库文件名，与用户存档分开存放。
constexpr std::string_view kDefaultSceneDbPath = "einstein_scene.db";

/// @brief 去掉新存档名或改名输入两端的空格，保留中间的空格。
/// @throws std::invalid_argument 名称为空、过长、含控制字符或不是有效的 UTF-8。
[[nodiscard]] std::string normalize_save_name(std::string_view input);

/// 存档管理器。构造时打开数据库，首次操作时建表或校验已有结构。
class SaveManager {
public:
    /// @param db_path 数据库文件路径，不存在时自动创建；构造期间复制，不要求调用方长期持有
    /// @throws std::runtime_error 打开数据库或启用外键失败
    explicit SaveManager(std::string_view db_path);

    /// @brief 仅新建存档。返回 false 表示名称已被占用，原对局和历史均未修改。
    /// @throws std::invalid_argument 存档名、局面或配置不合法。
    /// @throws std::runtime_error 数据库操作失败。
    [[nodiscard]] bool try_create_save(const std::string& name, const core::Game& game,
                                       const ai::PlayerConfig& opponent);

    /// @brief 保存整局棋，允许覆盖同名存档。仅用于已确认覆盖或约定自动覆盖的场景。
    /// @note 覆盖时保留原 ID，失败时旧档不变。
    /// @throws std::invalid_argument 存档名、局面或配置不合法。
    /// @throws std::runtime_error 数据库操作失败。
    void save_game(const std::string& name, const core::Game& game,
                   const ai::PlayerConfig& opponent);

    /// @brief 以当前局面作为起点保存，不附带此前的走子。供现场快照和人工局面使用。
    void save_snapshot(const std::string& name, const core::GameSnapshot& snapshot,
                       const ai::PlayerConfig& opponent);

    /// @brief 读档并重演。没有该存档返回空，记录损坏时抛出 std::runtime_error。
    [[nodiscard]] std::optional<SavedGame> load_game(const std::string& name);

    /// @brief 从最近保存开始列出存档名，同一秒按名称升序。
    [[nodiscard]] std::vector<std::string> list_saves();

    /// @brief 重命名不改变保存时间或走子记录。原名不存在或新名冲突时报错。
    void rename_save(const std::string& name, const std::string& new_name);

    /// @brief 一并删除该存档和关联的走子，不存在时报告错误。
    void delete_save(const std::string& name);

private:
    void ensure_schema();
    bool write_game(const std::string& name, const core::Game& game,
                    const ai::PlayerConfig& opponent, bool allow_overwrite);

    Database db_;
    bool schema_checked_ = false;
};

}  // namespace storage
