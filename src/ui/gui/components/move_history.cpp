/// @file src/ui/gui/components/move_history.cpp
/// @brief 格式化走子记录，区分玩家和电脑并显示最新一手。

#include "move_history.h"

#include <QLabel>
#include <QScrollBar>
#include <QVBoxLayout>

#include "theme.h"
#include "ui/move_text.h"

namespace gui {

MoveHistory::MoveHistory(QWidget* parent) : QListWidget(parent) {
    setObjectName(QStringLiteral("historyList"));
    // 空提示放在视口上，不占用记录行号。
    auto* layout = new QVBoxLayout(viewport());
    empty_ = new QLabel(QStringLiteral("暂无记录"), viewport());
    empty_->setObjectName(QStringLiteral("emptyHistory"));
    layout->addWidget(empty_, 0, Qt::AlignCenter);
}

void MoveHistory::resizeEvent(QResizeEvent* event) {
    // 只在原本显示最新一手时跟随底部，保留玩家上翻回看时的位置。
    const auto* bar = verticalScrollBar();
    const bool at_bottom = bar->value() == bar->maximum();
    QListWidget::resizeEvent(event);
    if (at_bottom) {
        scrollToBottom();
    }
}

void MoveHistory::reset_moves(const core::Game& game) {
    clear();
    empty_->setVisible(game.history().empty());
    for (const auto& record : game.history()) {
        append_move(record, game.get_state().player1_side);
    }
}

void MoveHistory::append_move(const core::MoveRecord& record, core::Side human_side) {
    const bool human = record.piece.side == human_side;
    const auto line = QStringLiteral("%1  %2")
                          .arg(count() + 1, 2, 10, QLatin1Char('0'))
                          .arg(QString::fromStdString(ui::move_text(record, human_side)));
    empty_->hide();
    auto* item = new QListWidgetItem(line, this);
    item->setToolTip(QStringLiteral("骰点 %1").arg(record.dice));
    item->setForeground(theme::color(human ? theme::kTextHi : theme::kTextMid));
    scrollToBottom();
}

}  // namespace gui
