/// @file src/ui/gui/dialogs/save_load_dialog.cpp
/// @brief 两种形态共用一套控件，按 mode_ 分支搭建与校验。
///
/// 打开即查库（list_saves），新存档后必须重新打开才能看到新列表；校验集中在
/// on_confirm_clicked，不满足就留在对话框里，全部通过才 accept()。

#include "save_load_dialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QString>
#include <QVBoxLayout>
#include <stdexcept>
#include <string>

#include "storage/save_manager.h"
#include "theme.h"

namespace gui {

SaveLoadDialog::SaveLoadDialog(DialogMode mode, QWidget* parent)
    : PanelDialog(
          mode == DialogMode::Save ? QStringLiteral("保存游戏") : QStringLiteral("读取存档"), 412,
          parent),
      mode_(mode) {
    // 临时对象只为拿一次列表；数据库打不开时异常从构造函数抛给调用方，
    // 因此调用方必须把“构造 + exec”整体放进 try。
    storage::SaveManager save_manager(storage::kDefaultDbPath);
    const auto saves = save_manager.list_saves();

    if (mode_ == DialogMode::Save) {
        // 点已有存档名可以回填输入框，覆盖仍需二次确认。
        column_->addWidget(new QLabel(QStringLiteral("存档名称")));
        name_input_ = new QLineEdit(this);
        name_input_->setPlaceholderText(QStringLiteral("例如：绝地反击"));
        column_->addWidget(name_input_);

        // 明确告知同名会被覆盖，避免玩家以为产生了第二个副本。
        if (!saves.empty()) {
            column_->addWidget(new QLabel(QStringLiteral("已有存档（同名将覆盖）")));
        }
    } else if (saves.empty()) {
        column_->addWidget(new QLabel(QStringLiteral("当前没有任何存档。")));
    }

    // 列表内容原样来自数据库，顺序是最近保存在前（list_saves 按时间倒序）。
    list_widget_ = new QListWidget(this);
    for (const auto& name : saves) {
        list_widget_->addItem(QString::fromStdString(name));
    }
    list_widget_->setFixedHeight(154);
    list_widget_->setVisible(!saves.empty());
    column_->addWidget(list_widget_);

    auto* actions = new QHBoxLayout;
    auto* cancel = new QPushButton(QStringLiteral("取消"));
    auto* confirm_btn = new QPushButton(mode_ == DialogMode::Save ? QStringLiteral("保存")
                                                                  : QStringLiteral("读取"));
    confirm_btn->setDefault(true);
    theme::set_variant(confirm_btn, QStringLiteral("primary"));
    actions->addWidget(cancel, 1);
    actions->addWidget(confirm_btn, 1);
    column_->addLayout(actions);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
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
    // 读取模式预选第一行（即最近一条），省掉一次点击；空库时保持无选中。
    if (mode_ == DialogMode::Load && !saves.empty()) {
        list_widget_->setCurrentRow(0);
    }
}

void SaveLoadDialog::on_confirm_clicked() {
    // 两种模式的合格条件不同，但处理方式一致：不合格就 warning 并 return，
    // 合格才 accept()，让 exec() 返回 QDialog::Accepted 交给调用方继续。
    if (mode_ == DialogMode::Save) {
        const QString name = name_input_->text().trimmed();
        if (name.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("错误"), QStringLiteral("存档名不能为空"));
            return;
        }

        // 同名保存最终由 SaveManager 的 INSERT OR REPLACE 覆盖；覆盖会丢失旧档，
        // 所以先让用户确认一次，默认按钮选 No，避免回车误覆盖。
        if (!list_widget_->findItems(name, Qt::MatchExactly).isEmpty()) {
            const auto answer = QMessageBox::question(
                this, QStringLiteral("覆盖存档"), QStringLiteral("已存在同名存档，确定要覆盖吗？"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer != QMessageBox::Yes) {
                return;
            }
        }
        accept();
    } else {
        // 同步确认时再次检查当前选择。
        if (!list_widget_->currentItem()) {
            QMessageBox::warning(this, QStringLiteral("错误"), QStringLiteral("请选择一个存档"));
            return;
        }
        accept();
    }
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
