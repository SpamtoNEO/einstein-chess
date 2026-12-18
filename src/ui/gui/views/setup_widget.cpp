/// @file src/ui/gui/views/setup_widget.cpp
/// @brief 布阵页负责开局选项，棋盘和棋托的操作交给 SetupBoard。

#include "setup_widget.h"

#include <QButtonGroup>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "ai/ai.h"
#include "components/board_row.h"
#include "components/opponent_editor.h"
#include "dialogs/panel_dialog.h"
#include "theme.h"

namespace gui {

namespace {

QLabel* section(const QString& text) {
    auto* label = new QLabel(text);
    label->setObjectName(QStringLiteral("sectionLabel"));
    return label;
}

// 矮窗口只滚动对手选项，阵营和开局按钮始终可见。
QScrollArea* scrollable(QWidget* contents) {
    auto* area = new QScrollArea;
    area->setObjectName(QStringLiteral("opponentScroll"));
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setWidget(contents);
    contents->setAutoFillBackground(false);
    return area;
}

}  // namespace

SetupWidget::SetupWidget(QWidget* parent, const WindowActions& actions) : QWidget(parent) {
    setObjectName(QStringLiteral("setupPage"));
    setAttribute(Qt::WA_StyledBackground);
    auto* page = new QVBoxLayout(this);
    page->setContentsMargins(24, 14, 24, 22);
    page->setSpacing(14);

    auto* header = new QHBoxLayout;
    auto* back =
        new QPushButton(QIcon(QStringLiteral(":/art/back.png")), QStringLiteral("返回主页"));
    theme::set_variant(back, QStringLiteral("link"));
    auto* title = new QLabel(QStringLiteral("开局布阵"));
    title->setObjectName(QStringLiteral("setupTitle"));
    header->addWidget(back);
    header->addSpacing(12);
    header->addWidget(title);
    header->addStretch();
    actions.add_to(*header);
    page->addLayout(header);
    connect(back, &QPushButton::clicked, this, &SetupWidget::back_requested);

    board_ = new SetupBoard(this);
    auto* panel = new QFrame;
    panel->setObjectName(QStringLiteral("sidePanel"));
    panel->setFixedWidth(360);
    auto* column = new QVBoxLayout(panel);
    column->setContentsMargins(18, 16, 18, 18);
    column->setSpacing(10);
    page->addLayout(new BoardRow(board_, panel, 24), 1);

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
        button->setMinimumHeight(56);
        button->setCheckable(true);
        button->setChecked(red);
        theme::set_variant(button, QStringLiteral("side"));
        group->addButton(button);
        sides->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, side]() { board_->set_side(side); });
    }
    column->addLayout(sides);
    column->addSpacing(4);
    add_opponent_controls(*column);

    auto* divider = new QFrame;
    divider->setObjectName(QStringLiteral("setupDivider"));
    divider->setFixedHeight(1);
    column->addWidget(divider);
    auto* footer = new QHBoxLayout;
    progress_ = new QLabel;
    progress_->setObjectName(QStringLiteral("setupProgress"));
    fill_button_ = new QPushButton;
    theme::set_variant(fill_button_, QStringLiteral("link"));
    complete_button_ = new QPushButton(QStringLiteral("补齐剩余"));
    complete_button_->setObjectName(QStringLiteral("completeLayout"));
    theme::set_variant(complete_button_, QStringLiteral("link"));
    footer->addWidget(progress_, 1);
    footer->addWidget(complete_button_);
    footer->addWidget(fill_button_);
    column->addLayout(footer);
    start_button_ = new QPushButton;
    start_button_->setObjectName(QStringLiteral("startGame"));
    start_button_->setMinimumHeight(46);
    theme::set_variant(start_button_, QStringLiteral("primary"));
    column->addWidget(start_button_);
    connect(board_, &SetupBoard::changed, this, &SetupWidget::update_actions);
    connect(complete_button_, &QPushButton::clicked, board_, &SetupBoard::fill_remaining);
    connect(fill_button_, &QPushButton::clicked, this, [this]() {
        if (board_->placed_count()) {
            board_->clear();
        } else {
            board_->fill_remaining();
        }
    });
    connect(start_button_, &QPushButton::clicked, this, &SetupWidget::confirm);
    update_actions();
}

void SetupWidget::add_opponent_controls(QVBoxLayout& column) {
    auto* row = new QHBoxLayout;
    row->addWidget(section(QStringLiteral("电脑对手")), 1);
    auto* mode = new QButtonGroup(this);
    auto* preset = new QPushButton(QStringLiteral("预设"));
    auto* custom = new QPushButton(QStringLiteral("自定义"));
    for (auto* button : {preset, custom}) {
        button->setCheckable(true);
        theme::set_variant(button, QStringLiteral("tab"));
        mode->addButton(button);
        row->addWidget(button);
    }
    preset->setChecked(true);
    column.addLayout(row);

    options_ = new QStackedWidget;
    options_->addWidget(scrollable(make_presets()));
    column.addWidget(options_, 1);
    // 参数表单可能需要滚动，错误原因始终留在开局按钮附近。
    error_ = new QLabel;
    error_->setObjectName(QStringLiteral("opponentError"));
    error_->setTextFormat(Qt::PlainText);
    error_->setWordWrap(true);
    column.addWidget(error_);
    connect(custom, &QPushButton::toggled, this, &SetupWidget::switch_opponent);
}

QWidget* SetupWidget::make_presets() {
    auto* list = new QWidget;
    auto* column = new QVBoxLayout(list);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    presets_ = new QButtonGroup(this);
    for (const auto& preset : ai::kLevelPresets) {
        auto* button = new QPushButton;
        button->setObjectName(QString::fromUtf8(preset.token));
        button->setCheckable(true);
        button->setMinimumHeight(54);
        button->setMaximumHeight(92);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        theme::set_variant(button, QStringLiteral("preset"));
        presets_->addButton(button, static_cast<int>(preset.level));
        column->addWidget(button, 1);

        const QString name = QString::fromUtf8(preset.name);
        const QString hint = QString::fromUtf8(preset.hint);
        button->setAccessibleName(name);
        button->setAccessibleDescription(hint);
        button->setToolTip(QString::fromStdString(preset.description()));
        auto* grid = new QGridLayout(button);
        grid->setContentsMargins(12, 4, 10, 4);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(1);
        auto* mark = new QLabel;
        mark->setObjectName(QStringLiteral("presetMark"));
        mark->setFixedSize(14, 14);
        grid->addWidget(mark, 0, 0, 2, 1);
        auto* title = new QLabel(name);
        title->setObjectName(QStringLiteral("presetTitle"));
        grid->addWidget(title, 0, 1, Qt::AlignBottom);
        if (preset.level == ai::kDefaultLevel) {
            auto* recommended = new QLabel(QStringLiteral("推荐"));
            recommended->setObjectName(QStringLiteral("presetRecommended"));
            grid->addWidget(recommended, 0, 2, Qt::AlignLeft | Qt::AlignBottom);
        }
        grid->setColumnStretch(2, 1);
        auto* description = new QLabel(hint);
        description->setObjectName(QStringLiteral("presetHint"));
        grid->addWidget(description, 1, 1, 1, 2, Qt::AlignTop);
        connect(button, &QPushButton::toggled, mark, [mark](bool selected) {
            theme::set_variant(mark, selected ? QStringLiteral("selected") : QString{});
        });
        button->setChecked(preset.level == ai::kDefaultLevel);
    }
    return list;
}

void SetupWidget::switch_opponent(bool custom) {
    // 首次沿用当前预设，之后直接切页，保留尚未填完的参数。
    if (custom && !editor_) {
        const auto level = static_cast<ai::Level>(presets_->checkedId());
        editor_ = new OpponentEditor(ai::level_preset(level));
        options_->addWidget(scrollable(editor_));
        connect(editor_, &OpponentEditor::changed, this, &SetupWidget::update_actions);
    }
    options_->setCurrentIndex(custom ? 1 : 0);
    update_actions();
}

void SetupWidget::begin_setup() {
    board_->clear();
}

void SetupWidget::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        if (qobject_cast<QLineEdit*>(focusWidget())) {
            setFocus(Qt::OtherFocusReason);
        } else if (!board_->cancel_selection()) {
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
    complete_button_->setVisible(count && remaining);
    const bool valid = options_->currentIndex() == 0 || editor_->opponent().has_value();
    error_->setText(valid ? QString{} : editor_->error_message());
    error_->setVisible(!valid);
    start_button_->setEnabled(valid && (!count || !remaining));
    if (!count) {
        start_button_->setText(QStringLiteral("按默认布阵开局"));
    } else if (remaining) {
        start_button_->setText(QStringLiteral("还差 %1 枚").arg(remaining));
    } else {
        start_button_->setText(QStringLiteral("开始对局"));
    }
}

void SetupWidget::confirm() {
    const auto opponent = get_opponent();
    if (!opponent) {
        return;
    }
    if (!board_->placed_count()) {
        board_->fill_remaining();
    }
    if (!core::Board::is_valid_layout(board_->pieces())) {
        PanelDialog::alert(this, QStringLiteral("布阵错误"), QStringLiteral("请摆好每一枚棋子。"));
        return;
    }
    emit game_requested(board_->side(), board_->pieces(), *opponent);
}

std::optional<ai::PlayerConfig> SetupWidget::get_opponent() const {
    if (options_->currentIndex() == 0) {
        return ai::level_preset(static_cast<ai::Level>(presets_->checkedId()));
    }
    return editor_->opponent();
}

}  // namespace gui
