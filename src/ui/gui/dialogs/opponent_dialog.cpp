/// @file src/ui/gui/dialogs/opponent_dialog.cpp
/// @brief 根据算法切换表单，确认时只读取参与本局决策的参数。

#include "opponent_dialog.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>
#include <exception>
#include <type_traits>
#include <utility>

#include "theme.h"

namespace gui {

namespace {

// 每行的标题、输入框和单位共用一个容器，切换算法时一同显隐。
void add_row(QVBoxLayout& column, QWidget* label, QWidget* field, QWidget* tail = nullptr) {
    auto* row = new QWidget;
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    label->setFixedWidth(102);
    layout->addWidget(label);
    layout->addWidget(field, 1);
    if (tail) {
        layout->addWidget(tail);
    }
    column.addWidget(row);
}

QLabel* unit(const QString& text) {
    auto* label = new QLabel(text);
    label->setFixedWidth(74);
    label->setObjectName(QStringLiteral("parameterUnit"));
    return label;
}

QLineEdit* number_row(QVBoxLayout& column, const QString& title, const QString& name,
                      const QString& value, const QString& suffix) {
    auto* input = new QLineEdit(value);
    input->setObjectName(name);
    add_row(column, new QLabel(title), input, unit(suffix));
    return input;
}

void show_row(QWidget* field, bool visible) {
    field->parentWidget()->setVisible(visible);
}

class TimeLimitDialog final : public PanelDialog {
public:
    explicit TimeLimitDialog(QWidget* parent)
        : PanelDialog(QStringLiteral("启用限时搜索？"), 388, parent) {
        auto* message = new QLabel(QStringLiteral(
            "机器负载会影响搜索深度。\n即使局面和骰点相同，读档后电脑也可能改变走法。"
            "\n\n实际等待时间可能超过设定的时限。"));
        message->setWordWrap(true);
        column_->addWidget(message);

        auto* buttons = new QHBoxLayout;
        auto* cancel = new QPushButton(QStringLiteral("取消"));
        auto* enable = new QPushButton(QStringLiteral("启用限时"));
        cancel->setDefault(true);
        theme::set_variant(enable, QStringLiteral("primary"));
        buttons->addWidget(cancel, 1);
        buttons->addWidget(enable, 1);
        column_->addLayout(buttons);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(enable, &QPushButton::clicked, this, &QDialog::accept);
    }
};

}  // namespace

OpponentDialog::OpponentDialog(const ai::Opponent& original, QWidget* parent)
    : PanelDialog(QStringLiteral("自定义对手"), 444, parent), opponent_(original) {
    setObjectName("opponentDialog");
    const auto& config = original.config();
    algorithm_ = new QComboBox;
    algorithm_->setObjectName(QStringLiteral("algorithm"));
    for (const auto kind : ai::kSearchKinds) {
        algorithm_->addItem(QString::fromStdString(ai::player_name(ai::custom_defaults(kind))),
                            static_cast<int>(kind));
    }
    algorithm_->setCurrentIndex(algorithm_->findData(static_cast<int>(config.search)));
    add_row(*column_, new QLabel(QStringLiteral("搜索算法")), algorithm_);

    evaluation_ = new QComboBox;
    evaluation_->setObjectName(QStringLiteral("evaluation"));
    evaluation_->addItem(QStringLiteral("竞速表"), static_cast<int>(ai::EvalKind::Race));
    evaluation_->addItem(QStringLiteral("n-tuple"), static_cast<int>(ai::EvalKind::Ntuple));
    evaluation_->setCurrentIndex(evaluation_->findData(static_cast<int>(config.eval)));
    add_row(*column_, new QLabel(QStringLiteral("评估方法")), evaluation_);

    path_ = new QLineEdit(QString::fromStdString(config.weights_path));
    path_->setObjectName(QStringLiteral("weightsPath"));
    path_->setPlaceholderText(QStringLiteral("留空使用默认权重"));
    auto* browse = new QPushButton(QStringLiteral("浏览…"));
    browse->setAutoDefault(false);
    add_row(*column_, new QLabel(QStringLiteral("权重文件")), path_, browse);
    endgame_ = new QCheckBox(QStringLiteral("使用四子残局表"));
    endgame_->setChecked(config.use_endgame_table);
    endgame_->setObjectName(QStringLiteral("useEndgame"));
    add_row(*column_, new QLabel(QStringLiteral("残局")), endgame_);

    const auto& search = config.expectiminimax;
    depth_ = number_row(*column_, QStringLiteral("最大深度"), QStringLiteral("maxDepth"),
                        QString::number(search.max_depth), QStringLiteral("层"));
    nodes_ = number_row(*column_, QStringLiteral("节点预算"), QStringLiteral("nodeBudget"),
                        QString::number(search.node_budget), QStringLiteral("个节点"));
    timed_ = new QCheckBox(QStringLiteral("每步限时"));
    timed_->setObjectName(QStringLiteral("timed"));
    timed_->setChecked(search.time_budget_ms > 0);
    const auto ms = timed_->isChecked() ? search.time_budget_ms
                                        : ai::kBotzoneConfig.expectiminimax.time_budget_ms;
    milliseconds_ = new QLineEdit(QString::number(ms));
    milliseconds_->setObjectName(QStringLiteral("timeBudget"));
    add_row(*column_, timed_, milliseconds_, unit(QStringLiteral("毫秒")));
    minimum_ = number_row(*column_, QStringLiteral("起始深度"), QStringLiteral("minDepth"),
                          QString::number(search.min_depth), QStringLiteral("层"));

    const auto mcts = config.search == ai::SearchKind::Mcts
                          ? config.mcts
                          : ai::custom_defaults(ai::SearchKind::Mcts).mcts;
    playouts_ = number_row(*column_, QStringLiteral("模拟次数"), QStringLiteral("playouts"),
                           QString::number(mcts.playouts), QStringLiteral("次"));
    exploration_ =
        number_row(*column_, QStringLiteral("探索系数"), QStringLiteral("exploration"),
                   QString::number(mcts.exploration, 'g', QLocale::FloatingPointShortest),
                   QStringLiteral("大于 0"));
    leaf_depth_ = number_row(*column_, QStringLiteral("叶节点补搜"), QStringLiteral("leafDepth"),
                             QString::number(mcts.leaf_search_depth), QStringLiteral("层"));
    const auto graph = config.search == ai::SearchKind::Graph
                           ? config.graph
                           : ai::custom_defaults(ai::SearchKind::Graph).graph;
    graph_nodes_ = number_row(*column_, QStringLiteral("节点上限"), QStringLiteral("graphNodes"),
                              QString::number(graph.max_nodes), QStringLiteral("个节点"));

    hint_ = new QLabel;
    hint_->setObjectName(QStringLiteral("opponentHint"));
    error_ = new QLabel;
    error_->setObjectName(QStringLiteral("opponentError"));
    for (auto* label : {hint_, error_}) {
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        column_->addWidget(label);
    }

    auto* buttons = new QHBoxLayout;
    auto* cancel = new QPushButton(QStringLiteral("取消"));
    auto* apply_button = new QPushButton(QStringLiteral("应用"));
    apply_button->setDefault(true);
    theme::set_variant(apply_button, QStringLiteral("primary"));
    buttons->addWidget(cancel, 1);
    buttons->addWidget(apply_button, 1);
    column_->addLayout(buttons);

    connect(browse, &QPushButton::clicked, this, [this]() {
        const auto file =
            QFileDialog::getOpenFileName(this, QStringLiteral("选择权重文件"), path_->text(),
                                         QStringLiteral("权重文件 (*.bin);;全部文件 (*)"));
        if (!file.isEmpty()) {
            path_->setText(file);
        }
    });
    connect(algorithm_, &QComboBox::currentIndexChanged, this, &OpponentDialog::refresh_fields);
    connect(evaluation_, &QComboBox::currentIndexChanged, this, &OpponentDialog::refresh_fields);
    connect(nodes_, &QLineEdit::textChanged, this, &OpponentDialog::refresh_fields);
    connect(timed_, &QCheckBox::clicked, this, &OpponentDialog::confirm_time_limit);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(apply_button, &QPushButton::clicked, this, &OpponentDialog::apply);
    refresh_fields();
}

const ai::Opponent& OpponentDialog::opponent() const {
    return opponent_;
}

ai::SearchKind OpponentDialog::algorithm() const {
    return static_cast<ai::SearchKind>(algorithm_->currentData().toInt());
}

bool OpponentDialog::uses_ntuple() const {
    return ai::supports_endgame(algorithm()) &&
           evaluation_->currentData().toInt() == static_cast<int>(ai::EvalKind::Ntuple);
}

void OpponentDialog::refresh_fields() {
    error_->hide();
    const auto kind = algorithm();
    const bool search = ai::supports_endgame(kind);
    const bool expect = kind == ai::SearchKind::Expectiminimax;
    const bool iterative = timed_->isChecked() || nodes_->text().toLongLong() > 0;
    show_row(evaluation_, search);
    show_row(path_, uses_ntuple());
    show_row(endgame_, search);
    show_row(depth_, expect);
    show_row(nodes_, expect);
    show_row(milliseconds_, expect);
    milliseconds_->setEnabled(timed_->isChecked());
    show_row(minimum_, expect && iterative);
    for (auto* field : {playouts_, exploration_, leaf_depth_}) {
        show_row(field, kind == ai::SearchKind::Mcts);
    }
    show_row(graph_nodes_, kind == ai::SearchKind::Graph);

    switch (kind) {
        case ai::SearchKind::Expectiminimax:
            hint_->setText(
                iterative ? QStringLiteral("最大深度和节点预算填 0 "
                                           "表示不限。达到任一限制，或已经算到终局时停止加深。")
                          : QStringLiteral("当前按固定深度搜索。设置节点预算或每步限时后，可以选择"
                                           "逐层加深的起始深度。"));
            break;
        case ai::SearchKind::Mcts:
            hint_->setText(
                QStringLiteral("探索系数越大，越愿意尝试走得少的棋。模拟达到手数上限后才会补搜，填 "
                               "0 则直接评估。"));
            break;
        case ai::SearchKind::Graph:
            hint_->setText(
                QStringLiteral("节点上限越高，通常需要的内存和时间越多。最多可展开 %1 个节点。")
                    .arg(ai::kMaxGraphNodes));
            break;
        case ai::SearchKind::Random:
            hint_->setText(QStringLiteral("从所有合法走法中随机选一步，每一步被选中的机会相同。"));
            break;
        case ai::SearchKind::Greedy:
            hint_->setText(
                QStringLiteral("能直接获胜就走那一步，否则按竞速表选择当前评分最高的走法。"));
            break;
        case ai::SearchKind::Defense:
            hint_->setText(
                QStringLiteral("优先获胜，然后尽量避免对手进角或吃掉己方离目标最近的棋子。"));
            break;
    }
    adjustSize();
}

void OpponentDialog::confirm_time_limit() {
    if (timed_->isChecked()) {
        TimeLimitDialog dialog(this);
        timed_->setChecked(dialog.exec() == QDialog::Accepted);
    }
    refresh_fields();
    if (timed_->isChecked()) {
        milliseconds_->setFocus();
        milliseconds_->selectAll();
    }
}

void OpponentDialog::show_error(QLineEdit* input, const QString& message) {
    // 文件路径可能很长，保留开头的原因，悬停可看完整消息。
    error_->setText(error_->fontMetrics().elidedText(message, Qt::ElideRight, hint_->width()));
    error_->setToolTip(message);
    error_->show();
    adjustSize();
    if (input) {
        input->setFocus();
        input->selectAll();
    }
}

void OpponentDialog::apply() {
    const auto read_integer = [this](QLineEdit* input, auto& value, const QString& name,
                                     long long low, long long high) {
        bool ok = false;
        const auto number = input->text().trimmed().toLongLong(&ok);
        if (!ok || number < low || number > high) {
            show_error(input,
                       QStringLiteral("%1应为 %2 到 %3 之间的整数。").arg(name).arg(low).arg(high));
            return false;
        }
        using Value = std::remove_reference_t<decltype(value)>;
        value = static_cast<Value>(number);
        return true;
    };

    auto config = ai::custom_defaults(algorithm());
    if (ai::supports_endgame(config.search)) {
        config.use_endgame_table = endgame_->isChecked();
        if (uses_ntuple()) {
            config.eval = ai::EvalKind::Ntuple;
            const auto file = path_->text().trimmed();
            if (!file.isEmpty()) {
                config.weights_path = QFileInfo(file).absoluteFilePath().toStdString();
            }
        }
    }
    if (config.search == ai::SearchKind::Expectiminimax) {
        auto& search = config.expectiminimax;
        if (!read_integer(depth_, search.max_depth, QStringLiteral("最大深度"), 0,
                          ai::kMaxSearchDepth) ||
            !read_integer(nodes_, search.node_budget, QStringLiteral("节点预算"), 0,
                          ai::kMaxNodeBudget)) {
            return;
        }
        if (timed_->isChecked() &&
            !read_integer(milliseconds_, search.time_budget_ms, QStringLiteral("每步限时"), 1,
                          ai::kMaxTimeBudgetMs)) {
            return;
        }
        if (search.has_budget()) {
            const int limit = search.max_depth == 0 ? ai::kMaxSearchDepth : search.max_depth;
            if (!read_integer(minimum_, search.min_depth, QStringLiteral("起始深度"), 1, limit)) {
                return;
            }
        } else if (search.max_depth == 0) {
            show_error(depth_, QStringLiteral("最大深度为 0 时，请设置节点预算或勾选每步限时。"));
            return;
        }
    } else if (config.search == ai::SearchKind::Mcts) {
        if (!read_integer(playouts_, config.mcts.playouts, QStringLiteral("模拟次数"), 1,
                          ai::kMaxMctsPlayouts)) {
            return;
        }
        bool ok = false;
        config.mcts.exploration = exploration_->text().trimmed().toDouble(&ok);
        if (!ok || !std::isfinite(config.mcts.exploration) || config.mcts.exploration <= 0) {
            show_error(exploration_, QStringLiteral("探索系数须为大于 0 的有限数。"));
            return;
        }
        if (!read_integer(leaf_depth_, config.mcts.leaf_search_depth, QStringLiteral("补搜深度"), 0,
                          ai::kMaxLeafSearchDepth)) {
            return;
        }
    } else if (config.search == ai::SearchKind::Graph &&
               !read_integer(graph_nodes_, config.graph.max_nodes, QStringLiteral("节点上限"), 1,
                             ai::kMaxGraphNodes)) {
        return;
    }

    try {
        ai::Opponent choice(std::move(config));
        choice.prepare();
        opponent_ = std::move(choice);
        accept();
    } catch (const std::exception& error) {
        show_error(uses_ntuple() ? path_ : nullptr, QString::fromUtf8(error.what()));
    }
}

}  // namespace gui
