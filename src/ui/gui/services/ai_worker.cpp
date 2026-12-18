/// @file src/ui/gui/services/ai_worker.cpp
/// @brief 用对局副本计算电脑走法，将结果送回界面线程。

#include "ai_worker.h"

#include <exception>

#include "ai/ai.h"
#include "ai/opponent.h"

namespace gui {

void AiWorker::prepare(const ai::PlayerConfig& opponent) {
    QString message;
    try {
        ai::prepare_opponent(opponent);
    } catch (const std::exception& error) {
        message = QString::fromUtf8(error.what());
    } catch (...) {
        message = QStringLiteral("无法准备电脑对手");
    }
    emit prepared(message);
}

void AiWorker::search(const std::shared_ptr<AiTask>& task) {
    try {
        ai::set_random_seed(task->seed);
        const auto move = ai::decide_move(task->state, task->opponent, nullptr, &task->cancelled);
        emit finished(task, move);
    } catch (const ai::SearchCancelled&) {
        // 界面已经离开这一手，无需落子或提示错误。
    } catch (const std::exception& error) {
        emit finished(task, QString::fromUtf8(error.what()));
    } catch (...) {
        emit finished(task, QStringLiteral("未知的搜索错误"));
    }
}

}  // namespace gui
