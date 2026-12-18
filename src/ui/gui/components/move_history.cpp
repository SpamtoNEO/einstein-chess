/// @file src/ui/gui/components/move_history.cpp
/// @brief 格式化走子记录，区分玩家和电脑并显示最新一手。

#include "move_history.h"

#include <QLabel>
#include <QVBoxLayout>

#include "theme.h"

namespace gui {

namespace {

QString piece_name(core::Piece piece) {
    const auto side = piece.side == core::Side::Red ? QStringLiteral("R") : QStringLiteral("B");
    return side + QString::number(piece.id);
}

}  // namespace

MoveHistory::MoveHistory(QWidget* parent) : QListWidget(parent) {
    setObjectName(QStringLiteral("historyList"));
    // 空提示放在视口上，不占用记录行号。
    auto* layout = new QVBoxLayout(viewport());
    empty_ = new QLabel(QStringLiteral("暂无记录"), viewport());
    empty_->setObjectName(QStringLiteral("emptyHistory"));
    layout->addWidget(empty_, 0, Qt::AlignCenter);
}

void MoveHistory::clear_moves() {
    clear();
    empty_->show();
}

void MoveHistory::append_move(const core::GameState& before, core::Move move) {
    const bool human = before.current_side == before.player1_side;
    QString line = QStringLiteral("%1  %2 %3 (%4,%5)→(%6,%7)")
                       .arg(count() + 1, 2, 10, QLatin1Char('0'))
                       .arg(human ? QStringLiteral("你") : QStringLiteral("电脑"))
                       .arg(piece_name(before.board.at(move.from)))
                       .arg(move.from.x)
                       .arg(move.from.y)
                       .arg(move.to.x)
                       .arg(move.to.y);
    const auto captured = before.board.at(move.to);
    if (captured.side != core::Side::None) {
        line += QStringLiteral(" 吃 ") + piece_name(captured);
    }

    empty_->hide();
    auto* item = new QListWidgetItem(line, this);
    item->setForeground(theme::color(human ? theme::kTextHi : theme::kTextMid));
    scrollToBottom();
}

}  // namespace gui
