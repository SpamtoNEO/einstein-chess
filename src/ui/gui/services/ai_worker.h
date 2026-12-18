/// @file src/ui/gui/services/ai_worker.h
/// @brief 电脑走子任务与工作线程的计算入口。

#pragma once

#include <QObject>
#include <QString>
#include <atomic>
#include <cstdint>
#include <memory>
#include <variant>

#include "ai/config.h"
#include "core/game.h"

namespace gui {

/// @brief 每次请求有独立的局面副本。两条线程只通过取消标志共享可变状态。
struct AiTask {
    AiTask(const core::Game& game, const ai::PlayerConfig& choice)
        : state(game.get_state()), opponent(choice), seed(game.seed()) {
    }

    const core::GameState state;
    const ai::PlayerConfig opponent;
    const std::uint32_t seed;
    std::atomic_bool cancelled{false};
};

/// @brief 搜索成功时交付走法，失败时交付原因。已取消的任务无需回报。
using AiResult = std::variant<core::Move, QString>;

/// @brief 常驻工作线程，只操作请求里的数据。落子和界面更新由对局页负责。
class AiWorker : public QObject {
    Q_OBJECT
public slots:
    /// @brief 在搜索所在线程校验配置，并按需加载四子表和权重。
    void prepare(const ai::PlayerConfig& opponent);

    /// @brief 按本次请求的种子和配置选步，不让异常穿过 Qt 事件循环。
    void search(const std::shared_ptr<AiTask>& task);

signals:
    /// @brief 准备完成，空字符串表示成功。
    void prepared(const QString& error);

    /// @brief 带回原任务，供界面识别排队期间已作废的结果。
    void finished(const std::shared_ptr<AiTask>& task, const AiResult& result);
};

}  // namespace gui
