/// @file src/ai/opponent.h
/// @brief 人机对局中，玩家可以选预设档位或自行指定参数。

#pragma once

#include <optional>
#include <string>
#include <variant>

#include "ai.h"

namespace ai {

/// @brief 预设只记档位，自定义保留玩家提交的配置。两者都能交给同一套搜索入口。
class Opponent {
public:
    /// @brief 从菜单或存档中的档位创建对手。
    Opponent(Level level = kDefaultLevel) : choice_(level) {
    }

    /// @brief 校验并接管自定义配置。文件是否可用留到准备对局时检查。
    explicit Opponent(PlayerConfig config);

    /// @brief 自定义对手没有预设编号。
    [[nodiscard]] std::optional<Level> level() const;
    /// @brief 本局的实际配置，引用在对手被替换或销毁前有效。
    [[nodiscard]] const PlayerConfig& config() const&;
    const PlayerConfig& config() const&& = delete;
    /// @brief 预设显示档位名，自定义额外显示该算法的主要参数。
    [[nodiscard]] std::string name() const;
    /// @brief 开局或读档前校验所需的文件，缺失或损坏时报告原因。
    void prepare() const;

private:
    std::variant<Level, PlayerConfig> choice_;
};

/// @brief 自定义时沿用同算法的产品默认值，未设档位的算法取自身默认值。
[[nodiscard]] PlayerConfig custom_defaults(SearchKind search);

}  // namespace ai
