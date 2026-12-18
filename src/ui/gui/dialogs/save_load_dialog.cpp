/// @file src/ui/gui/dialogs/save_load_dialog.cpp
/// @brief 在对局页选择保存名称，在主页读取、重命名或删除存档。

#include "save_load_dialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QVBoxLayout>
#include <exception>
#include <string>
#include <utility>

#include "theme.h"

namespace gui {
namespace {

class RenameDialog final : public PanelDialog {
public:
    RenameDialog(const QString& original, QWidget* parent)
        : PanelDialog(QStringLiteral("重命名存档"), 370, parent) {
        input_ = new QLineEdit(original);
        input_->selectAll();
        column_->addWidget(input_);
        auto* apply = add_actions(QStringLiteral("确认改名"));
        apply->setEnabled(false);
        connect(input_, &QLineEdit::textChanged, this, [apply, original](const QString& text) {
            const auto name = text.trimmed();
            apply->setEnabled(!name.isEmpty() && name != original);
        });
        connect(apply, &QPushButton::clicked, this, &QDialog::accept);
        input_->setFocus();
    }

    QString name() const {
        return input_->text();
    }

private:
    QLineEdit* input_;
};

}  // namespace

SaveLoadDialog::SaveLoadDialog(std::optional<storage::SavedGame> pending, QWidget* parent)
    : PanelDialog(pending ? QStringLiteral("保存游戏") : QStringLiteral("读取存档"), 412, parent),
      pending_(std::move(pending)) {
    summary_ = new QLabel;
    list_widget_ = new QListWidget(this);
    list_widget_->setFixedHeight(154);
    if (pending_) {
        column_->addWidget(new QLabel(QStringLiteral("存档名称")));
        name_input_ = new QLineEdit(this);
        name_input_->setPlaceholderText(QStringLiteral("例如：绝地反击"));
        column_->addWidget(name_input_);
        column_->addWidget(summary_);
    } else {
        add_management();
    }
    column_->addWidget(list_widget_);
    auto* confirm_btn = add_actions(pending_ ? QStringLiteral("保存") : QStringLiteral("读取"));
    connect(confirm_btn, &QPushButton::clicked, this, &SaveLoadDialog::on_confirm_clicked);
    confirm_btn->setEnabled(false);
    if (pending_) {
        connect(name_input_, &QLineEdit::textChanged, this, [confirm_btn](const QString& name) {
            confirm_btn->setEnabled(!name.trimmed().isEmpty());
        });
        connect(list_widget_, &QListWidget::itemClicked, this,
                [this](QListWidgetItem* item) { name_input_->setText(item->text()); });
        name_input_->setFocus();
    } else {
        connect(list_widget_, &QListWidget::currentRowChanged, this,
                [confirm_btn](int row) { confirm_btn->setEnabled(row >= 0); });
    }
    refresh_list();
}

void SaveLoadDialog::add_management() {
    auto* row = new QHBoxLayout;
    auto* rename = new QPushButton(QStringLiteral("重命名"));
    auto* remove = new QPushButton(QStringLiteral("删除"));
    row->addWidget(summary_, 1);
    row->setSpacing(18);
    for (auto* button : {rename, remove}) {
        button->setAutoDefault(false);
        button->setEnabled(false);
        theme::set_variant(button, QStringLiteral("link"));
        row->addWidget(button);
        connect(list_widget_, &QListWidget::currentRowChanged, this,
                [button](int index) { button->setEnabled(index >= 0); });
    }
    column_->addLayout(row);
    connect(rename, &QPushButton::clicked, this, &SaveLoadDialog::rename_selected);
    connect(remove, &QPushButton::clicked, this, &SaveLoadDialog::delete_selected);
}

void SaveLoadDialog::refresh_list(const QString& selected) {
    const auto saves = manager_.list_saves();
    list_widget_->clear();
    int row = 0;
    for (const auto& name : saves) {
        const auto text = QString::fromUtf8(name);
        if (text == selected) {
            row = list_widget_->count();
        }
        auto* item = new QListWidgetItem(text, list_widget_);
        item->setToolTip(text);
    }
    list_widget_->setVisible(!saves.empty());
    if (pending_) {
        summary_->setText(QStringLiteral("已有存档（同名需确认覆盖）"));
        summary_->setVisible(!saves.empty());
    } else {
        summary_->setText(saves.empty()
                              ? QStringLiteral("当前没有任何存档。")
                              : QStringLiteral("共 %1 份存档").arg(list_widget_->count()));
        list_widget_->setCurrentRow(saves.empty() ? -1 : row);
        list_widget_->setFocus();
    }
}

void SaveLoadDialog::rename_selected() {
    const auto name = get_selected_name();
    if (!name) {
        return;
    }
    RenameDialog dialog(QString::fromUtf8(*name), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    try {
        const auto target = storage::normalize_save_name(dialog.name().toStdString());
        manager_.rename_save(*name, target);
        refresh_list(QString::fromUtf8(target));
    } catch (const std::exception& error) {
        PanelDialog::alert(this, QStringLiteral("重命名失败"), QString::fromUtf8(error.what()));
    }
}

void SaveLoadDialog::delete_selected() {
    const auto name = get_selected_name();
    if (!name) {
        return;
    }
    const auto message = QStringLiteral("确定删除“%1”和全部走子记录吗？\n删除后无法恢复。")
                             .arg(QString::fromUtf8(*name));
    if (!PanelDialog::confirm(this, QStringLiteral("删除存档？"), message,
                              QStringLiteral("删除"))) {
        return;
    }
    try {
        manager_.delete_save(*name);
        refresh_list();
    } catch (const std::exception& error) {
        PanelDialog::alert(this, QStringLiteral("删除失败"), QString::fromUtf8(error.what()));
    }
}

void SaveLoadDialog::on_confirm_clicked() {
    if (!pending_) {
        if (list_widget_->currentItem()) {
            accept();
        }
        return;
    }

    try {
        const auto input = name_input_->text().toStdString();
        if (!manager_.try_create_save(input, pending_->game, pending_->opponent)) {
            const auto name = storage::normalize_save_name(input);
            const auto message = QStringLiteral("存档“%1”已存在。\n覆盖后将无法恢复原来的对局。")
                                     .arg(QString::fromUtf8(name));
            if (!PanelDialog::confirm(this, QStringLiteral("覆盖存档？"), message,
                                      QStringLiteral("覆盖"))) {
                return;
            }
            manager_.save_game(name, pending_->game, pending_->opponent);
        }
        accept();
    } catch (const std::exception& error) {
        PanelDialog::alert(this, QStringLiteral("保存失败"), QString::fromUtf8(error.what()));
    }
}

std::optional<std::string> SaveLoadDialog::get_selected_name() const {
    // 没有选中项时返回 nullopt；确认按钮已拦住空库，这里的空值只可能来自
    // 调用方绕过界面直接取值。
    const auto* item = list_widget_->currentItem();
    if (item == nullptr) {
        return std::nullopt;
    }
    return item->text().toStdString();
}

}  // namespace gui
