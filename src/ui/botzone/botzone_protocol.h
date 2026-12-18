/// @file src/ui/botzone/botzone_protocol.h
/// @brief 解析 Botzone 消息，用当前局面生成布阵或走子响应。

#pragma once

#include <cstddef>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string_view>

#include "ai/ai.h"

namespace botzone {

/// 读入和解析共用的单帧上限，不含换行符。
inline constexpr std::size_t kMaxFrameBytes = 1024 * 1024;

/// @brief 输入不符合协议或四子表无法加载，程序应返回空响应并退出。
class ProtocolError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// @brief 构造不含布阵和走法的空响应。
[[nodiscard]] nlohmann::json empty_response();

/// @brief 处理完整历史中的最后一条请求，或长时运行时收到的单条请求。
/// @note 传入对局缓存时，布阵或收到完整历史会清空旧结果。
/// @return 空历史和布阵请求返回排列，走子请求返回坐标，未知阶段返回空响应。
/// @throws ProtocolError 请求字段或局面非法。AI 决策异常原样传给调用方。
[[nodiscard]] nlohmann::json handle_request(const nlohmann::json& input,
                                            const ai::PlayerConfig& config = ai::kBotzoneConfig,
                                            ai::SearchCache* cache = nullptr);

/// @brief 检查单行 JSON 的长度和嵌套深度，解析后交给 handle_request()。
/// @note AI 决策异常原样传给调用方。
/// @throws ProtocolError 输入超限、JSON 语法错误，或请求字段与局面不合法。
[[nodiscard]] nlohmann::json handle_line(std::string_view line,
                                         const ai::PlayerConfig& config = ai::kBotzoneConfig,
                                         ai::SearchCache* cache = nullptr);

}  // namespace botzone
