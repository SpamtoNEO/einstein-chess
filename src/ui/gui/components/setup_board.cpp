/// @file src/ui/gui/components/setup_board.cpp
/// @brief 在一块控件内处理棋盘和棋托之间的点选、拖放与交换。

#include "setup_board.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>

#include "theme.h"

namespace gui {

namespace {

constexpr int kPieces = static_cast<int>(core::Board::kPiecesPerSide);
constexpr int kGap = 14;
constexpr int kPadding = 6;

// 盘和托盘等宽，托盘高度只够放一排棋子。两个区域都随窗口居中。
struct SetupGeometry {
    BoardGeometry board;
    QRect tray;
    int seat_size;

    QRect seat(int id) const {
        return {tray.left() + (tray.width() - seat_size * kPieces) / 2 + (id - 1) * seat_size,
                tray.top() + kPadding, seat_size, seat_size};
    }

    int seat_at(QPoint point) const {
        for (int id = 1; id <= kPieces; ++id) {
            if (seat(id).contains(point)) {
                return id;
            }
        }
        return 0;
    }

    std::optional<int> slot_at(core::Side side, QPoint point) const {
        const auto pos = board.position(point);
        return pos ? core::Board::start_index(side, *pos) : std::nullopt;
    }
};

SetupGeometry geometry_for(const QRect& area) {
    const int span =
        std::min(area.width(), (area.height() - kGap - 2 * kPadding) * kPieces / (kPieces + 1));
    const int seat = (span - 2 * kPadding) / kPieces;
    const int tray_height = seat + 2 * kPadding;
    const int x = area.left() + (area.width() - span) / 2;
    const int y = area.top() + (area.height() - span - kGap - tray_height) / 2;
    constexpr int kFrame = BoardGeometry::kFrame;
    return {BoardGeometry(QRect(x, y, span, span).adjusted(kFrame, kFrame, -kFrame, -kFrame)),
            QRect(x, y + span + kGap, span, tray_height), seat};
}

void draw_empty_slot(QPainter& painter, const QRect& cell) {
    // 加号与虚线圈共用几何中心，避免字体基线带来的偏移。
    const QPointF center = QRectF(cell).center();
    const double radius = cell.width() * 0.37;
    painter.setPen(QPen(theme::color(theme::kGoldLight), 1.5, Qt::DashLine));
    painter.setBrush(QColor(30, 23, 18, 57));
    painter.drawEllipse(center, radius, radius);
    const double arm = cell.width() * 0.09;
    painter.setPen(QPen(theme::color(theme::kGoldLight), 2, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(center - QPointF(arm, 0), center + QPointF(arm, 0));
    painter.drawLine(center - QPointF(0, arm), center + QPointF(0, arm));
}

}  // namespace

SetupBoard::SetupBoard(QWidget* parent) : QWidget(parent) {
    setMinimumSize(340, 420);
    setFocusPolicy(Qt::ClickFocus);
}

void SetupBoard::set_side(core::Side side) {
    side_ = side;
    refresh(selected_);
}

void SetupBoard::clear() {
    pieces_.fill(0);
    refresh();
}

void SetupBoard::fill_remaining() {
    // 补齐时按棋托顺序取子，忽略当前手动选中的棋子。
    selected_ = 0;
    for (auto& slot : pieces_) {
        if (slot == 0) {
            slot = current_piece();
        }
    }
    refresh();
}

const core::Board::Layout& SetupBoard::pieces() const {
    return pieces_;
}

core::Side SetupBoard::side() const {
    return side_;
}

int SetupBoard::placed_count() const {
    return kPieces - static_cast<int>(std::count(pieces_.begin(), pieces_.end(), 0));
}

bool SetupBoard::on_board(int id) const {
    return id != 0 && std::find(pieces_.begin(), pieces_.end(), id) != pieces_.end();
}

int SetupBoard::current_piece() const {
    if (selected_ != 0) {
        return selected_;
    }
    for (int id = 1; id <= kPieces; ++id) {
        if (!on_board(id)) {
            return id;
        }
    }
    return 0;
}

void SetupBoard::refresh(int selection) {
    press_.reset();
    selected_ = selection;
    update();
    emit changed();
}

bool SetupBoard::cancel_selection() {
    if (!press_ && !selected_) {
        return false;
    }
    refresh();
    return true;
}

void SetupBoard::place(int id, int index) {
    if (!id) {
        return;
    }
    // 棋盘上的棋子与目标格交换。来自棋托时直接替换，原编号自然回到棋托。
    const auto from = std::find(pieces_.begin(), pieces_.end(), id);
    if (from != pieces_.end()) {
        *from = pieces_[index];
    }
    pieces_[index] = id;
    refresh();
}

void SetupBoard::take_back(int id) {
    std::replace(pieces_.begin(), pieces_.end(), id, 0);
    refresh();
}

void SetupBoard::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const auto geom = geometry_for(rect());
    const auto point = event->pos();
    const auto index = geom.slot_at(side_, point);
    const int seat = geom.seat_at(point);
    if (!index && !seat) {
        return;
    }
    const int id = index ? pieces_[*index] : (on_board(seat) ? 0 : seat);
    press_ = Press{point, point, id};
}

void SetupBoard::mouseMoveEvent(QMouseEvent* event) {
    if (!press_) {
        return;
    }
    press_->current = event->pos();
    if ((press_->origin - press_->current).manhattanLength() >= QApplication::startDragDistance()) {
        press_->moved = true;
    }
    if (press_->moved) {
        update();
    }
}

void SetupBoard::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !press_) {
        return;
    }
    const auto press = *press_;
    press_.reset();
    update();
    const auto geom = geometry_for(rect());
    const auto point = event->pos();
    const auto index = geom.slot_at(side_, point);
    if (press.moved ||
        (press.origin - point).manhattanLength() >= QApplication::startDragDistance()) {
        if (press.piece && index) {
            place(press.piece, *index);
        } else if (press.piece && geom.tray.contains(point) && on_board(press.piece)) {
            take_back(press.piece);
        }
        return;
    }

    if (index && index == geom.slot_at(side_, press.origin)) {
        // 自动待放的棋子不抢点击，点盘上已有棋子优先选中它。
        const int occupant = pieces_[*index];
        if (occupant && !selected_) {
            refresh(occupant);
        } else {
            place(current_piece(), *index);
        }
    } else if (const int seat = geom.seat_at(point); seat && seat == geom.seat_at(press.origin)) {
        if (on_board(seat)) {
            take_back(seat);
        } else {
            refresh(seat == selected_ ? 0 : seat);
        }
    }
}

bool SetupBoard::event(QEvent* event) {
    if (press_ && (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide ||
                   event->type() == QEvent::UngrabMouse)) {
        press_.reset();
        update();
    }
    return QWidget::event(event);
}

void SetupBoard::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const auto geom = geometry_for(rect());
    art_.draw_board(painter, geom.board);
    const int dragging = press_ && press_->moved ? press_->piece : 0;
    const auto& positions = core::Board::start_positions(side_);
    for (std::size_t i = 0; i < positions.size(); ++i) {
        const auto cell = geom.board.cell(positions[i]);
        const int id = pieces_[i];
        painter.fillRect(cell, QColor(255, 187, 76, 18));
        if (!id || id == dragging) {
            draw_empty_slot(painter, cell);
        } else {
            art_.draw_piece(painter, cell, {side_, id});
            if (id == selected_) {
                draw_ring(painter, cell, Mark::Selected);
            }
        }
        if (dragging && cell.contains(press_->current)) {
            painter.setPen(QPen(theme::color(theme::kAccent), 2));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(cell.adjusted(1, 1, -1, -1));
        }
    }

    painter.setBrush(QColor(17, 19, 23));
    painter.setPen(dragging && geom.tray.contains(press_->current) ? theme::color(theme::kAccent)
                                                                   : QColor(92, 87, 80));
    painter.drawRoundedRect(geom.tray.adjusted(1, 1, -1, -1), 13, 13);
    const int next = current_piece();
    for (int id = 1; id <= kPieces; ++id) {
        const auto seat = geom.seat(id);
        if (!on_board(id) && id != dragging) {
            art_.draw_piece(painter, seat, {side_, id});
            if (!dragging && id == next) {
                draw_ring(painter, seat, selected_ ? Mark::Selected : Mark::Selectable);
            }
        } else {
            const double radius = geom.seat_size * 0.38;
            painter.setBrush(QColor(34, 36, 40));
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(QRectF(seat).center(), radius, radius);
            auto font = painter.font();
            font.setPixelSize(geom.seat_size / 3);
            painter.setFont(font);
            painter.setPen(theme::color(theme::kTextMid));
            painter.drawText(seat, Qt::AlignCenter, QString::number(id));
        }
    }
    if (dragging) {
        QRect moving(0, 0, geom.board.cell_size, geom.board.cell_size);
        moving.moveCenter(press_->current);
        art_.draw_piece(painter, moving, {side_, dragging});
    }
}

}  // namespace gui
