/// @file src/ui/gui/views/setup_widget.cpp
/// @brief 布阵页负责开局选项，棋盘和棋托的操作交给 SetupBoard。

#include "setup_widget.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "dialogs/opponent_dialog.h"
#include "dialogs/panel_dialog.h"
#include "theme.h"

namespace gui {

namespace {

QLabel* section(const QString& text) {
    auto* label = new QLabel(text);
    label->setObjectName("sectionLabel");
    return label;
}

}  // namespace

SetupWidget::SetupWidget(QWidget* parent, const AudioActions& audio) : QWidget(parent) {
    setObjectName("setupPage");
    setAttribute(Qt::WA_StyledBackground);
    auto* page = new QVBoxLayout(this);
    page->setContentsMargins(24, 14, 24, 22);
    page->setSpacing(14);

    auto* header = new QHBoxLayout;
    auto* back = new QPushButton(QIcon(":/art/back.png"), QStringLiteral("返回主页"));
    theme::set_variant(back, QStringLiteral("link"));
    auto* title = new QLabel(QStringLiteral("开局布阵"));
    title->setObjectName("setupTitle");
    header->addWidget(back);
    header->addSpacing(12);
    header->addWidget(title);
    header->addStretch();
    audio.add_to(*header);
    page->addLayout(header);
    connect(back, &QPushButton::clicked, this, &SetupWidget::back_requested);

    auto* body = new QHBoxLayout;
    body->setSpacing(24);
    board_ = new SetupBoard(this);
    body->addWidget(board_, 3);
    auto* panel = new QFrame;
    panel->setObjectName("sidePanel");
    panel->setMinimumWidth(284);
    panel->setMaximumWidth(360);
    auto* column = new QVBoxLayout(panel);
    column->setContentsMargins(20, 20, 20, 20);
    column->setSpacing(12);
    body->addWidget(panel, 2);
    page->addLayout(body, 1);

    column->addWidget(section(QStringLiteral("你的阵营")));
    auto* sides = new QHBoxLayout;
    auto* group = new QButtonGroup(this);
    const QPixmap pieces(QStringLiteral(":/art/pieces.png"));
    const int half = pieces.width() / 2;
    for (const auto side : {core::Side::Red, core::Side::Blue}) {
        const bool red = side == core::Side::Red;
        auto* button = new QPushButton(red ? QStringLiteral("红方\n先手 · 左上")
                                           : QStringLiteral("蓝方\n后手 · 右下"));
        button->setIcon(QIcon(pieces.copy(red ? 0 : half, 0, half, pieces.height())
                                  .scaledToWidth(56, Qt::SmoothTransformation)));
        button->setIconSize(QSize(20, 20));
        button->setMinimumHeight(64);
        button->setCheckable(true);
        button->setChecked(red);
        theme::set_variant(button, QStringLiteral("side"));
        group->addButton(button);
        sides->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, side]() { board_->set_side(side); });
    }
    column->addLayout(sides);
    column->addSpacing(6);
    add_opponent_controls(*column);

    column->addStretch();
    auto* divider = new QFrame;
    divider->setObjectName("setupDivider");
    divider->setFixedHeight(1);
    column->addWidget(divider);
    auto* actions = new QHBoxLayout;
    progress_ = new QLabel;
    progress_->setObjectName("setupProgress");
    fill_button_ = new QPushButton;
    theme::set_variant(fill_button_, QStringLiteral("link"));
    actions->addWidget(progress_, 1);
    actions->addWidget(fill_button_);
    column->addLayout(actions);
    start_button_ = new QPushButton;
    start_button_->setMinimumHeight(46);
    theme::set_variant(start_button_, QStringLiteral("primary"));
    column->addWidget(start_button_);
    connect(board_, &SetupBoard::changed, this, &SetupWidget::update_actions);
    connect(fill_button_, &QPushButton::clicked, this, [this]() {
        if (board_->placed_count()) {
            board_->clear();
        } else {
            board_->fill_default();
        }
    });
    connect(start_button_, &QPushButton::clicked, this, &SetupWidget::confirm);
    update_actions();
}

void SetupWidget::add_opponent_controls(QVBoxLayout& column) {
    auto* row = new QHBoxLayout;
    row->addWidget(section(QStringLiteral("电脑对手")), 1);
    edit_button_ = new QPushButton(QStringLiteral("编辑"));
    edit_button_->setObjectName("editOpponent");
    theme::set_variant(edit_button_, QStringLiteral("link"));
    row->addWidget(edit_button_);
    column.addLayout(row);

    level_combo_ = new QComboBox(this);
    level_combo_->setObjectName(QStringLiteral("opponentPreset"));
    for (const auto& preset : ai::kLevelPresets) {
        QString title = QString::fromUtf8(preset.name);
        if (preset.level == ai::kDefaultLevel) {
            title += QStringLiteral("（推荐）");
        }
        level_combo_->addItem(title, static_cast<int>(preset.level));
    }
    level_combo_->addItem(QStringLiteral("自定义…"));
    level_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    level_combo_->setCurrentIndex(level_combo_->findData(static_cast<int>(ai::kDefaultLevel)));
    column.addWidget(level_combo_);
    opponent_hint_ = new QLabel;
    opponent_hint_->setObjectName("opponentHint");
    opponent_hint_->setTextFormat(Qt::PlainText);
    opponent_hint_->setWordWrap(true);
    column.addWidget(opponent_hint_);
    update_opponent_hint();
    connect(edit_button_, &QPushButton::clicked, this, &SetupWidget::edit_opponent);
    connect(level_combo_, &QComboBox::currentIndexChanged, this, [this]() {
        const auto preset = level_combo_->currentData();
        if (preset.isValid()) {
            last_preset_ = static_cast<ai::Level>(preset.toInt());
        } else if (!custom_) {
            edit_opponent();
            return;
        }
        update_opponent_hint();
    });
}

void SetupWidget::begin_setup() {
    board_->clear();
}

void SetupWidget::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        if (!board_->cancel_selection()) {
            emit back_requested();
        }
        return;
    }
    QWidget::keyPressEvent(event);
}

void SetupWidget::update_actions() {
    const int count = board_->placed_count();
    const int remaining = static_cast<int>(core::Board::kPiecesPerSide) - count;
    QString text = QStringLiteral("已摆 %1/%2").arg(count).arg(core::Board::kPiecesPerSide);
    const int id = board_->current_piece();
    if (id) {
        text += (board_->on_board(id) ? QStringLiteral("  ·  移动 %1 号")
                                      : QStringLiteral("  ·  待放 %1 号"))
                    .arg(id);
    }
    progress_->setText(text);
    fill_button_->setText(count ? QStringLiteral("收回全部") : QStringLiteral("摆上默认"));
    start_button_->setEnabled(!count || !remaining);
    if (!count) {
        start_button_->setText(QStringLiteral("按默认布阵开局"));
    } else if (remaining) {
        start_button_->setText(QStringLiteral("还差 %1 枚").arg(remaining));
    } else {
        start_button_->setText(QStringLiteral("开始对局"));
    }
}

void SetupWidget::confirm() {
    if (!board_->placed_count()) {
        board_->fill_default();
    }
    if (!core::Board::is_valid_layout(board_->pieces())) {
        PanelDialog::alert(this, QStringLiteral("布阵错误"), QStringLiteral("请摆好每一枚棋子。"));
        return;
    }
    emit game_requested(board_->side(), board_->pieces(), get_opponent());
}

ai::Opponent SetupWidget::get_opponent() const {
    return level_combo_->currentData().isValid() || !custom_ ? ai::Opponent(last_preset_)
                                                             : *custom_;
}

void SetupWidget::update_opponent_hint() {
    const bool custom = !level_combo_->currentData().isValid() && custom_.has_value();
    edit_button_->setVisible(custom);
    if (custom) {
        opponent_hint_->setText(QString::fromStdString(custom_->name()));
    } else {
        const auto index = static_cast<std::size_t>(level_combo_->currentIndex());
        opponent_hint_->setText(QString::fromStdString(ai::kLevelPresets.at(index).description()));
    }
}

void SetupWidget::edit_opponent() {
    OpponentDialog dialog(get_opponent(), this);
    if (dialog.exec() != QDialog::Accepted) {
        if (!custom_) {
            level_combo_->setCurrentIndex(level_combo_->findData(static_cast<int>(last_preset_)));
        }
        return;
    }
    custom_ = dialog.opponent();
    update_opponent_hint();
}

}  // namespace gui
