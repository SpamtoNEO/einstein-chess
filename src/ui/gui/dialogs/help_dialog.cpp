/// @file src/ui/gui/dialogs/help_dialog.cpp
/// @brief 按玩家当前要做的事组织帮助，示例沿用对局页的棋盘和落点标记。

#include "help_dialog.h"

#include <QButtonGroup>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "ai/ai.h"
#include "components/board_widget.h"
#include "storage/save_manager.h"
#include "theme.h"
#include "ui/play_guide.h"

namespace gui {

namespace {

// 左侧只占标题的宽度，其余空间都留给正文。
QGridLayout* help_grid(QWidget* parent = nullptr) {
    auto* grid = new QGridLayout(parent);
    grid->setColumnStretch(1, 1);
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(10);
    return grid;
}

void add_entry(QGridLayout& grid, const QString& title, const QString& text) {
    auto* key = new QLabel(title);
    key->setObjectName(QStringLiteral("helpKey"));
    auto* body = new QLabel(text);
    body->setObjectName(QStringLiteral("helpBody"));
    body->setWordWrap(true);
    const int row = grid.rowCount();
    grid.addWidget(key, row, 0, Qt::AlignTop);
    grid.addWidget(body, row, 1, Qt::AlignTop);
}

QWidget* play_guide() {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout(page);
    row->setSpacing(20);
    auto* illustration = new QVBoxLayout;
    auto* board = new BoardWidget;
    board->setFixedSize(230, 230);
    core::GameState example;
    using core::Side;
    example.board.at({1, 0}) = {Side::Red, 1};
    example.board.at({2, 2}) = {Side::Red, 4};
    example.board.at({2, 3}) = {Side::Red, 5};
    example.board.at({0, 2}) = {Side::Red, 6};
    example.board.at({1, 4}) = {Side::Blue, 1};
    example.board.at({3, 3}) = {Side::Blue, 3};
    example.board.at({4, 2}) = {Side::Blue, 6};
    board->update_state(example, core::Pos{2, 2}, {}, {{2, 3}, {3, 2}, {3, 3}});
    illustration->addWidget(board);
    auto* caption = new QLabel(QStringLiteral("示例  ·  红方掷出 2 点，选中 4 号"));
    caption->setObjectName(QStringLiteral("helpKey"));
    illustration->addWidget(caption, 0, Qt::AlignHCenter);
    row->addLayout(illustration);

    auto* rules = help_grid();
    add_entry(*rules, QStringLiteral("胜负"), QString::fromUtf8(ui::guide::kGoal));
    add_entry(*rules, QStringLiteral("选子"),
              QString::fromUtf8(ui::guide::kSelection) + QString::fromUtf8(ui::guide::kExample));
    add_entry(*rules, QStringLiteral("方向"), QString::fromUtf8(ui::guide::kDirections));
    add_entry(*rules, QStringLiteral("落子"),
              QStringLiteral("点“掷骰子”，选带金圈的棋子。点金点走到空格，点虚线圈内的棋子会吃掉它"
                             "。再点起点可取消。"));
    add_entry(
        *rules, QStringLiteral("吃子"),
        QString::fromUtf8(ui::guide::kCapture) + QStringLiteral("图中红 4 能吃蓝 3，也能吃红 5。"));
    row->addLayout(rules, 1);
    return page;
}

QWidget* setup_guide() {
    auto* page = new QWidget;
    auto* grid = help_grid(page);
    add_entry(*grid, QStringLiteral("直接开局"),
              QStringLiteral("选好阵营和对手，留空棋盘，点“按默认布阵开局”。你的棋子按 1 到 6 "
                             "排列，电脑使用固定布阵。红方从左上角先走，蓝方从右下角后走。"));
    add_entry(
        *grid, QStringLiteral("放棋"),
        QStringLiteral("点三角区的加号，按 1 到 6 "
                       "依次放棋。想指定编号，先点下方棋托里的棋子再点目标格，或直接拖过去。"));
    add_entry(*grid, QStringLiteral("交换与收回"),
              QStringLiteral("依次点两枚盘上的棋子，或把一枚拖到另一枚上，就能交换。拖回棋托或点对"
                             "应空位可收回。换边会保留相对位置。"));
    add_entry(
        *grid, QStringLiteral("摆完开局"),
        QStringLiteral("“补齐剩余”按编号填满空位。摆满后点“开始对局”。想重来，点“收回全部”。"));
    add_entry(
        *grid, QStringLiteral("取消选择"),
        QStringLiteral("按 Esc 先退出输入框，再取消选中的棋子。没有选中棋子时，按 Esc 返回主页。"));
    return page;
}

QWidget* opponent_guide() {
    auto* page = new QWidget;
    auto* grid = help_grid(page);
    for (const auto& preset : ai::kLevelPresets) {
        add_entry(*grid, QString::fromUtf8(preset.name), QString::fromUtf8(preset.hint));
    }
    add_entry(*grid, QStringLiteral("自定义"),
              QStringLiteral("在布阵页选一个预设，再点“自定义”调整算法和参数。切回“预设”会保留草稿"
                             "，开局只使用当前选择。"));
    add_entry(*grid, QStringLiteral("思考时间"),
              QStringLiteral("搜索越深、模拟次数越多，等待通常越久。启用限时搜索后，电脑的走法可能"
                             "随机器负载改变。"));
    return page;
}

QWidget* save_guide() {
    auto* page = new QWidget;
    auto* grid = help_grid(page);
    add_entry(*grid, QStringLiteral("保存对局"),
              QStringLiteral("点“保存”，输入新名称或选中已有存档，同名覆盖需要确认。电脑思考时也可"
                             "以保存。返回主页前记得手动保存。"));
    add_entry(*grid, QStringLiteral("继续游戏"),
              QStringLiteral("在主页点“读取存档”，可读档、改名或删除。读档后恢复棋盘、骰点、对手和"
                             "走子记录。悬停某一手可看骰点。存档文件为 %1。")
                  .arg(QString::fromUtf8(storage::kDefaultDbPath)));
    add_entry(*grid, QStringLiteral("查看终局"),
              QStringLiteral("结算时点“查看棋盘”或按 Esc，可以回看并保存终局。"));
    add_entry(
        *grid, QStringLiteral("声音与显示"),
        QStringLiteral("右上角可以分别开关音乐和音效。按 F11 或点“窗口”与“全屏”切换显示方式。"));
    add_entry(
        *grid, QStringLiteral("游戏帮助"),
        QStringLiteral("在主页、布阵或对局时按 F1 打开帮助，按 Esc 关闭。查看帮助时棋盘暂停。"));
    return page;
}

}  // namespace

HelpDialog::HelpDialog(QWidget* parent, Topic initial)
    : PanelDialog(QStringLiteral("游戏帮助"), 700, parent) {
    auto* tabs = new QHBoxLayout;
    auto* group = new QButtonGroup(this);
    auto* pages = new QStackedWidget;
    const auto add_topic = [&](const QString& title, QWidget* page) {
        auto* area = new QScrollArea;
        area->setObjectName(QStringLiteral("helpScroll"));
        area->setWidgetResizable(true);
        area->setWidget(page);
        page->setAutoFillBackground(false);
        auto* button = new QPushButton(title);
        button->setCheckable(true);
        button->setAutoDefault(false);
        theme::set_variant(button, QStringLiteral("tab"));
        group->addButton(button, pages->addWidget(area));
        tabs->addWidget(button);
        return button;
    };
    auto* play = add_topic(QStringLiteral("走棋规则"), play_guide());
    auto* setup = add_topic(QStringLiteral("开局布阵"), setup_guide());
    add_topic(QStringLiteral("电脑对手"), opponent_guide());
    add_topic(QStringLiteral("存档与设置"), save_guide());
    connect(group, &QButtonGroup::idClicked, pages, &QStackedWidget::setCurrentIndex);
    (initial == Topic::Setup ? setup : play)->click();
    column_->addLayout(tabs);
    column_->addWidget(pages, 1);

    auto* close = new QPushButton(QStringLiteral("关闭"));
    close->setDefault(true);
    theme::set_variant(close, QStringLiteral("primary"));
    column_->addWidget(close, 0, Qt::AlignRight);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    setFixedHeight(qMin(478, maximumHeight()));
}

}  // namespace gui
