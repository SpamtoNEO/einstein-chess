/// @file src/ui/gui/dialogs/save_load_dialog.cpp
/// @brief 在对局页选择保存名称，在主页读取、重命名或删除存档。

#include "save_load_dialog.h"

#include <QByteArrayView>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QString>
#include <QStringDecoder>
#include <QVBoxLayout>
#include <QVariant>
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

#include "theme.h"
#include "ui/save_text.h"

Q_DECLARE_METATYPE(storage::SaveEntry)

namespace gui {
namespace {

// 存档名是一个字符串，开头的 U+FEFF 也属于名称。
QString editable_name(const std::string& name) {
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::ConvertInitialBom);
    return decoder(QByteArrayView(name));
}

QString display_name(const storage::SaveEntry& entry) {
    return QString::fromStdString(ui::save_text(entry.name));
}

class WeightFileDialog final : public PanelDialog {
public:
    WeightFileDialog(const std::string& path, QWidget* parent)
        : PanelDialog(QStringLiteral("确认权重文件"), 460, parent) {
        column_->addWidget(
            new QLabel(QStringLiteral("请核对存档指定的 n-tuple 文件，也可以另选文件。")));
        input_ = new QLineEdit(QString::fromStdString(path));
        input_->setCursorPosition(0);
        auto* browse = new QPushButton(QStringLiteral("浏览…"));
        browse->setAutoDefault(false);
        auto* row = new QHBoxLayout;
        row->addWidget(input_, 1);
        row->addWidget(browse);
        column_->addLayout(row);
        auto* use = add_actions(QStringLiteral("使用文件"), DefaultButton::Cancel);
        connect(use, &QPushButton::clicked, this, &QDialog::accept);
        connect(input_, &QLineEdit::textChanged, this,
                [use](const QString& text) { use->setEnabled(!text.trimmed().isEmpty()); });
        connect(browse, &QPushButton::clicked, this, [this]() {
            // 尚未确认存档路径，文件选择器从本机默认目录打开。
            const auto file =
                QFileDialog::getOpenFileName(this, QStringLiteral("选择权重文件"), {},
                                             QStringLiteral("权重文件 (*.bin);;全部文件 (*)"));
            if (!file.isEmpty()) {
                input_->setText(file);
            }
        });
    }

    std::string path() const {
        return QFileInfo(input_->text()).absoluteFilePath().toStdString();
    }

private:
    QLineEdit* input_;
};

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
    list_widget_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_widget_->setTextElideMode(Qt::ElideMiddle);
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
        connect(list_widget_, &QListWidget::itemSelectionChanged, this, [this]() {
            const auto entry = selected_save();
            name_input_->setText(entry ? editable_name(entry->name) : QString{});
        });
        connect(name_input_, &QLineEdit::textEdited, this, [this]() {
            // 手动输入表示按新名称保存，取消高亮时保留刚输入的文字。
            const QSignalBlocker blocker(list_widget_);
            list_widget_->clearSelection();
        });
        name_input_->setFocus();
    } else {
        connect(list_widget_, &QListWidget::itemSelectionChanged, this,
                [this, confirm_btn]() { confirm_btn->setEnabled(selected_save().has_value()); });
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
        connect(list_widget_, &QListWidget::itemSelectionChanged, this,
                [this, button]() { button->setEnabled(selected_save().has_value()); });
    }
    column_->addLayout(row);
    connect(rename, &QPushButton::clicked, this, &SaveLoadDialog::rename_selected);
    connect(remove, &QPushButton::clicked, this, &SaveLoadDialog::delete_selected);
}

void SaveLoadDialog::refresh_list(std::optional<std::int64_t> selected) {
    const auto saves = manager_.list_saves();
    list_widget_->clear();
    int row = 0;
    for (const auto& entry : saves) {
        const auto text = display_name(entry);
        if (entry.id == selected) {
            row = list_widget_->count();
        }
        auto* item = new QListWidgetItem(text, list_widget_);
        item->setData(Qt::UserRole, QVariant::fromValue(entry));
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
    const auto entry = selected_save();
    if (!entry) {
        return;
    }
    RenameDialog dialog(editable_name(entry->name), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    try {
        manager_.rename_save(entry->id, dialog.name().toStdString());
        refresh_list(entry->id);
    } catch (const std::exception& error) {
        PanelDialog::alert(this, QStringLiteral("重命名失败"), QString::fromUtf8(error.what()));
    }
}

void SaveLoadDialog::delete_selected() {
    const auto entry = selected_save();
    if (!entry) {
        return;
    }
    const auto message = QStringLiteral("确定删除“%1”和全部走子记录吗？\n删除后无法恢复。")
                             .arg(display_name(*entry));
    if (!PanelDialog::confirm(this, QStringLiteral("删除存档？"), message,
                              QStringLiteral("删除"))) {
        return;
    }
    try {
        manager_.delete_save(entry->id);
        refresh_list();
    } catch (const std::exception& error) {
        PanelDialog::alert(this, QStringLiteral("删除失败"), QString::fromUtf8(error.what()));
    }
}

void SaveLoadDialog::on_confirm_clicked() {
    if (!pending_) {
        if (selected_save()) {
            accept();
        }
        return;
    }

    try {
        auto entry = selected_save();
        if (!entry) {
            const auto result = manager_.try_create_save(name_input_->text().toStdString(),
                                                         pending_->game, pending_->opponent);
            if (result.created) {
                accept();
                return;
            }
            entry = result.entry;
        }
        if (storage::normalize_save_name(entry->name) != entry->name) {
            throw std::invalid_argument("旧存档名首尾有空格，请先在读取存档时重命名。");
        }
        const auto message = QStringLiteral("存档“%1”已存在。\n覆盖后将无法恢复原来的对局。")
                                 .arg(display_name(*entry));
        if (PanelDialog::confirm(this, QStringLiteral("覆盖存档？"), message,
                                 QStringLiteral("覆盖"))) {
            manager_.overwrite_save(entry->id, pending_->game, pending_->opponent);
            accept();
        }
    } catch (const std::exception& error) {
        PanelDialog::alert(this, QStringLiteral("保存失败"), QString::fromUtf8(error.what()));
    }
}

std::optional<storage::SavedGame> SaveLoadDialog::load_selected() {
    const auto entry = selected_save();
    if (!entry) {
        return std::nullopt;
    }
    auto saved = manager_.load_game(entry->id);
    if (!saved) {
        throw std::runtime_error("找不到该存档。");
    }
    if (saved->game.get_state().phase != core::Phase::GameOver &&
        !saved->opponent.weights_path.empty()) {
        WeightFileDialog dialog(saved->opponent.weights_path, parentWidget());
        if (dialog.exec() != QDialog::Accepted) {
            return std::nullopt;
        }
        saved->opponent.weights_path = dialog.path();
    }
    return saved;
}

std::optional<storage::SaveEntry> SaveLoadDialog::selected_save() const {
    const auto selected = list_widget_->selectedItems();
    if (selected.isEmpty()) {
        return std::nullopt;
    }
    return selected.front()->data(Qt::UserRole).value<storage::SaveEntry>();
}

}  // namespace gui
