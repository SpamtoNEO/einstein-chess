/// @file src/ai/ai.h
/// @brief 布阵与走子决策接口，按档位选择不同的决策实现。
///
/// 各档位共用同一套布阵策略与随机源，只在走子决策上不同：
/// - `Level::Random` 在全部合法着法中均匀随机，适合最低难度或作为对照基线；
/// - `Level::Search` 是固定深度的 Expectiminimax：己方/对方为 MAX/MIN 节点，
///   掷骰为 CHANCE 节点（1~6 等概率），叶节点用竞速分布表估算胜率；
/// - `Level::Mcts` 是带机会节点的蒙特卡洛树搜索：走子节点按 PUCT 选择，
///   掷骰节点按 1~6 等概率采样，叶节点用竞速表与固定深度 Expectiminimax 估值；
/// - `Level::MctsNtuple` 沿用同一套 PUCT，只在叶节点使用离线训练的 n-tuple
///   价值网络，用于对比“学习型评估”这一变量。
///
/// 规则、合法着法枚举与结算全部复用 core，AI 不维护第二套规则。
///
/// 线程约定：模块只保存一个种子，抽签引擎在每次决策时按“种子 + 局面”现构造，
/// 因此同一局面在同一种子下总是给出同一结果，读档不需要额外保存 AI 的状态；
/// 决策函数不修改传入局面，可与其它只读调用并发执行。

#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "config.h"
#include "core/game_state.h"
#include "core/types.h"

namespace ai {

/// @brief AI 档位预设；每个档位是一套搜索算法与评估函数的具名组合。
/// @note 新增档位时：追加枚举值，并在 `kLevelPresets` 中登记 token、展示名与组合。
///       搜索/评估分发由 `PlayerConfig` 统一完成，档位本身不写第二套 switch。
///       `kDefaultLevel` 取当前匹配赛实测最强的一档；新档位要验证后再决定是否切换。
enum class Level {
    Random = 0,      ///< 布阵与走子都均匀随机，只保证决策合法。
    Search = 1,      ///< 固定深度的 Expectiminimax（期望搜索）+ 竞速胜率评估。
    Mcts = 2,        ///< 带机会节点的蒙特卡洛树搜索 + 竞速先验。
    MctsNtuple = 3,  ///< 同一套 MCTS/PUCT，叶节点改用 n-tuple 学习价值。
};

/// @brief 一个档位预设：枚举值、命令行/CSV 标记、展示名与对应的组合配置。
struct LevelPreset {
    Level level;             ///< 枚举值
    std::string_view token;  ///< 供 CLI、CSV 与测试使用的小写 ASCII 标记
    std::string_view name;   ///< 供界面、日志与文档引用的中文展示名
    PlayerConfig config;     ///< 该预设对应的搜索/评估组合
};

/// @brief 档位预设表；新增档位只改这里与 `Level` 的枚举定义。
/// @note token 必须唯一且非空；`kAllLevels` 由这张表派生，避免两份档位列表漂移。
/// @note 这里的顺序是算法谱系与界面菜单顺序，不表示实测强度。
inline constexpr std::array kLevelPresets = {
    LevelPreset{Level::Random, "random", "随机",
                PlayerConfig{SearchKind::Random, EvalKind::Race, {}, {}, {}}},
    LevelPreset{Level::Search, "search", "期望搜索",
                PlayerConfig{SearchKind::Expectiminimax, EvalKind::Race, {}, {}, {}}},
    LevelPreset{Level::Mcts, "mcts", "蒙特卡洛树搜索",
                PlayerConfig{SearchKind::Mcts, EvalKind::Race, {}, {}, {}}},
    LevelPreset{Level::MctsNtuple, "ntuple", "蒙特卡洛树搜索 + n-tuple",
                PlayerConfig{SearchKind::Mcts, EvalKind::Ntuple, {}, {}, {}}},
};

/// @brief `LevelPreset` 的旧名字，保留给按元数据表遍历的调用方。
using LevelInfo = LevelPreset;

/// @brief 档位元数据表的旧名字；与 `kLevelPresets` 指向同一份数据。
inline constexpr auto& kLevelInfos = kLevelPresets;

/// @brief 未显式指定档位时使用的 AI。
/// @note 默认档取当前匹配赛最强的一档；切换需附 200 局以上配对结果，不能按算法新旧决定。
inline constexpr Level kDefaultLevel = Level::Search;

/// @brief 全部可选档位，由 `kLevelPresets` 派生，供界面生成下拉框与命令行菜单。
/// @note 长度由预设表推导，新增档位不需要再维护第二份列表。
inline constexpr auto kAllLevels = [] {
    std::array<Level, kLevelPresets.size()> levels{};
    for (std::size_t i = 0; i < kLevelPresets.size(); ++i) {
        levels[i] = kLevelPresets[i].level;
    }
    return levels;
}();

/// @brief 判断枚举值是否是已定义的 AI 档位。
/// @param level 待检查的档位
/// @return 属于 kAllLevels 时返回 true；越界的枚举值返回 false
/// @note 存档与协议边界用它拒绝 `static_cast<Level>(99)` 这类值，
///       避免把非法档位写进数据库或交给 `decide_move()`。
[[nodiscard]] constexpr bool is_valid_level(Level level) noexcept {
    for (const Level candidate : kAllLevels) {
        if (candidate == level) {
            return true;
        }
    }
    return false;
}

/// @brief AI 档位的展示名，供 CLI / GUI 输出或日志使用。
/// @param level 待取名的档位
/// @return `kLevelInfos` 中的中文名称；传入越界的枚举值时返回"未知"
[[nodiscard]] std::string level_name(Level level);

/// @brief AI 档位的命令行/CSV 标记。
/// @param level 待取标记的档位
/// @return `kLevelInfos` 中的小写 ASCII 标记；传入越界的枚举值时返回空串
[[nodiscard]] std::string_view level_token(Level level);

/// @brief 把命令行/CSV 标记解析成档位，大小写不敏感。
/// @param token 待解析的标记，例如 `random`、`search`、`mcts`、`ntuple`
/// @return 匹配的档位；空串或未知标记返回 `std::nullopt`
[[nodiscard]] std::optional<Level> parse_level_token(std::string_view token);

/// @brief 搜索算法的小写 ASCII 标记。
/// @param search 搜索算法
/// @return `random`、`search`、`mcts` 之一；越界值返回空串
[[nodiscard]] std::string_view search_token(SearchKind search);

/// @brief 评估函数的小写 ASCII 标记。
/// @param eval 评估函数
/// @return `race`、`ntuple` 之一；越界值返回空串
[[nodiscard]] std::string_view eval_token(EvalKind eval);

/// @brief 把标记解析成搜索算法，大小写不敏感。
/// @param token 待解析的标记
/// @return 匹配的搜索算法；空串或未知标记返回 `std::nullopt`
[[nodiscard]] std::optional<SearchKind> parse_search_token(std::string_view token);

/// @brief 把标记解析成评估函数，大小写不敏感。
/// @param token 待解析的标记
/// @return 匹配的评估函数；空串或未知标记返回 `std::nullopt`
[[nodiscard]] std::optional<EvalKind> parse_eval_token(std::string_view token);

/// @brief 组合配置的展示名，例如“期望搜索 + n-tuple”。
/// @param config 已通过 `is_valid_player_config()` 校验的组合
/// @return 搜索名 +（评估为 n-tuple 时的）“ + n-tuple”
[[nodiscard]] std::string player_name(const PlayerConfig& config);

/// @brief 查找档位预设。
/// @param level 档位
/// @return 指向静态预设的指针；越界枚举值返回 `nullptr`
[[nodiscard]] const PlayerConfig* level_preset(Level level) noexcept;

/// 随机生成 1~6 的一个排列，作为某一方的布阵方案。
/// 返回值语义与 core::Board::setup_custom 的 layout 参数一致：
/// 下标 i 对应己方第 i 个初始格（红方自左上、蓝方自右下按固定顺序排列）。
/// @note 各档位共用同一套随机布阵策略，因此本接口不接受 `Level`；
///       档位差异只体现在走子决策上。布阵只由当前种子决定：同一种子得到同一排列。
[[nodiscard]] std::array<int, core::Board::kChessCount> decide_layout();

/// @brief 显式设置随机种子，便于测试/复现。
/// 种子对整个进程生效；走子决策按“种子 + 局面”现构造引擎，因此同一种子下
/// 同一局面总是给出同一决策，读档后的续玩与存档前一致。
void set_random_seed(unsigned int seed);

/// @brief 估算当前行棋方的胜率，范围 [0, 1]。
/// 通过单方竞速分布表合成，不设"材料价值"项；终局直接返回 0/1。
/// @note 这是 Search、Mcts 与 MctsNtuple 共用的竞速评估接口；随机档没有局面评估模型，
///       因此本接口不接受 `Level`，始终按竞速表的口径计算。
/// @note 供诊断与测试使用；decide_move 的叶节点评估与此一致。
[[nodiscard]] double estimate_win_rate(const core::GameState& state);

/// @brief 按搜索/评估组合选择一步走法。
/// @param state 当前对局状态，只读
/// @param config 组合配置；`Random` 只能与 `Race` 组合
/// @return 一步合法走法
/// @throws std::invalid_argument 组合非法、阶段不对或没有合法着法
/// @throws std::runtime_error 需要 n-tuple 但权重文件缺失、格式不符或校验失败
/// @note 这是唯一的组合入口；`decide_move(Level)` 只是查预设后转调本函数。
[[nodiscard]] core::Move decide_move(const core::GameState& state, const PlayerConfig& config);

/// @brief 为当前回合方选择一步走法。
/// @param state 当前对局状态，只读
/// @param level AI 档位，默认 `kDefaultLevel`（当前为 `Search`）
/// @return 一步合法走法；具体策略由 level 决定
/// @throws std::invalid_argument phase 不是 `Player1Thinking` / `Player2Thinking`，
///         或 level 不是已定义的档位
/// @throws std::invalid_argument 枚举不到任何合法着法（局面不自洽）
[[nodiscard]] core::Move decide_move(const core::GameState& state, Level level = kDefaultLevel);

/// @brief 使用期望搜索档 + 自定义搜索配置选择一步走法。
/// @param state 当前对局状态，只读
/// @param config 搜索深度等参数；max_depth <= 0 时按 1 处理
/// @return 一步合法走法
/// @throws std::invalid_argument phase 不是 `Player1Thinking` / `Player2Thinking`
/// @throws std::invalid_argument 枚举不到任何合法着法（局面不自洽）
/// @note 本重载隐含 `Level::Search`；需要随机档或 Mcts 档时请显式传 `Level`。
[[nodiscard]] core::Move decide_move(const core::GameState& state, const SearchConfig& config);

/// @brief 使用期望搜索 + n-tuple 叶节点评估选择一步走法。
/// @param state 当前对局状态，只读
/// @param config 搜索深度与权重文件路径
/// @return 一步合法走法
/// @throws std::invalid_argument phase 不是 `Player1Thinking` / `Player2Thinking`
/// @throws std::invalid_argument 枚举不到任何合法着法（局面不自洽）
/// @throws std::runtime_error 权重文件缺失、格式不符或校验失败
/// @note 搜索结构与 `Search` 档一致，只替换叶节点估值；权重每步重新加载。
[[nodiscard]] core::Move decide_move(const core::GameState& state,
                                     const SearchNtupleConfig& config);

/// @brief 使用蒙特卡洛树搜索 + 自定义配置选择一步走法。
/// @param state 当前对局状态，只读
/// @param config 模拟次数、叶节点搜索深度与探索系数；模拟次数/深度非正数按 1 处理，
///        探索系数负数按 0 处理
/// @return 一步合法走法
/// @throws std::invalid_argument phase 不是 `Player1Thinking` / `Player2Thinking`
/// @throws std::invalid_argument 枚举不到任何合法着法（局面不自洽）
/// @note 本重载隐含 `Level::Mcts`。
[[nodiscard]] core::Move decide_move(const core::GameState& state, const MctsConfig& config);

/// @brief 使用 MCTS + n-tuple 叶节点评估选择一步走法。
/// @param state 当前对局状态，只读
/// @param config 权重文件路径与 MCTS 参数
/// @return 一步合法走法
/// @throws std::invalid_argument phase 不是 `Player1Thinking` / `Player2Thinking`
/// @throws std::invalid_argument 枚举不到任何合法着法（局面不自洽）
/// @throws std::runtime_error 权重文件缺失、格式不符或校验失败
/// @note 本重载隐含 `Level::MctsNtuple`；权重每步重新加载，不保留跨决策状态。
[[nodiscard]] core::Move decide_move(const core::GameState& state, const NtupleConfig& config);

}  // namespace ai
