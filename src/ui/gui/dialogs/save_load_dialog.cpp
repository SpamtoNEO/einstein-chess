/// @file src/ui/gui/dialogs/save_load_dialog.cpp
/// @brief 在对局页选择保存名称，在主页读取、重命名或删除存档。

#include "save_load_dialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QVBoxLayout>
#include <exception>
#include <stdexcept>
#include <string>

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
        return input_->text().trimmed();
    }

private:
    QLineEdit* input_;
};

}  // namespace

SaveLoadDialog::SaveLoadDialog(DialogMode mode, QWidget* parent)
    : PanelDialog(
          mode == DialogMode::Save ? QStringLiteral("保存游戏") : QStringLiteral("读取存档"), 412,
          parent),
      mode_(mode) {
    summary_ = new QLabel;
    list_widget_ = new QListWidget(this);
    list_widget_->setFixedHeight(154);
    if (mode_ == DialogMode::Save) {
        column_->addWidget(new QLabel(QStringLiteral("存档名称")));
        name_input_ = new QLineEdit(this);
        name_input_->setPlaceholderText(QStringLiteral("例如：绝地反击"));
        column_->addWidget(name_input_);
        column_->addWidget(summary_);
    } else {
        add_management();
    }
    column_->addWidget(list_widget_);
    auto* confirm_btn =
        add_actions(mode_ == DialogMode::Save ? QStringLiteral("保存") : QStringLiteral("读取"));
    connect(confirm_btn, &QPushButton::clicked, this, &SaveLoadDialog::on_confirm_clicked);
    confirm_btn->setEnabled(false);
    if (mode_ == DialogMode::Save) {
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
        const auto text = QString::fromStdString(name);
        if (text == selected) {
            row = list_widget_->count();
        }
        auto* item = new QListWidgetItem(text, list_widget_);
        item->setToolTip(text);
    }
    list_widget_->setVisible(!saves.empty());
    if (mode_ == DialogMode::Save) {
        summary_->setText(QStringLiteral("已有存档（同名将覆盖）"));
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
    RenameDialog dialog(QString::fromStdString(*name), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    try {
        manager_.rename_save(*name, dialog.name().toStdString());
        refresh_list(dialog.name());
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
                             .arg(QString::fromStdString(*name));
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
    if (mode_ == DialogMode::Save) {
        const QString name = name_input_->text().trimmed();
        if (name.isEmpty()) {
            PanelDialog::alert(this, QStringLiteral("无法保存"),
                               QStringLiteral("存档名不能为空。"));
            return;
        }

        if (!list_widget_->findItems(name, Qt::MatchExactly).isEmpty()) {
            const auto message =
                QStringLiteral("存档“%1”已存在。\n覆盖后将无法恢复原来的对局。").arg(name);
            if (!PanelDialog::confirm(this, QStringLiteral("覆盖存档？"), message,
                                      QStringLiteral("覆盖"))) {
                return;
            }
        }
    } else if (!list_widget_->currentItem()) {
        PanelDialog::alert(this, QStringLiteral("无法读取"), QStringLiteral("请选择一个存档。"));
        return;
    }
    accept();
}

std::string SaveLoadDialog::get_save_name() const {
    // Load 模式没有名称输入框，调用本方法属于契约违反；抛异常让错误尽早暴露，
    // 而不是返回空串，把“模式不对”伪装成一个合法的存档名。
    if (mode_ != DialogMode::Save || name_input_ == nullptr) {
        throw std::logic_error("SaveLoadDialog::get_save_name() 只能在 Save 模式调用");
    }
    // 取名字时就地 trim，写库用的就是这份干净的字符串，列表项本身不改。
    return name_input_->text().trimmed().toStdString();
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
