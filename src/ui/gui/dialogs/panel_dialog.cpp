/// @file src/ui/gui/dialogs/panel_dialog.cpp
/// @brief 统一卡片标题、边距和遮罩的生命周期。

#include "panel_dialog.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QStringList>
#include <QTextLayout>
#include <QTextOption>
#include <QVBoxLayout>

#include "theme.h"

namespace gui {

namespace {

// QLabel 即使允许换行也会截断连续的英文存档名或文件路径。
QString wrap_message(const QString& message, const QLabel& body) {
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAnywhere);
    auto paragraphs = message.split('\n');
    for (auto& paragraph : paragraphs) {
        QTextLayout text(paragraph, body.font());
        text.setTextOption(option);
        text.beginLayout();
        QStringList lines;
        for (auto line = text.createLine(); line.isValid(); line = text.createLine()) {
            line.setLineWidth(body.width());
            lines.append(paragraph.mid(line.textStart(), line.textLength()));
        }
        text.endLayout();
        paragraph = lines.join('\n');
    }
    return paragraphs.join('\n');
}

}  // namespace

PanelDialog::PanelDialog(const QString& title, int width, QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint) {
    setWindowTitle(title);
    setFixedWidth(width);
    setAttribute(Qt::WA_TranslucentBackground);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* panel = new QFrame;
    panel->setObjectName("dialogPanel");
    outer->addWidget(panel);
    column_ = new QVBoxLayout(panel);
    column_->setContentsMargins(24, 22, 24, 24);
    column_->setSpacing(12);
    auto* heading = new QLabel(title);
    heading->setObjectName("dialogTitle");
    column_->addWidget(heading);
}

PanelDialog::PanelDialog(const QString& title, const QString& message, QWidget* parent)
    : PanelDialog(title, 388, parent) {
    auto* body = new QLabel;
    body->setTextFormat(Qt::PlainText);
    body->setText(message);
    body->setWordWrap(true);
    column_->addWidget(body);
    layout()->activate();
    column_->activate();
    if (body->minimumSizeHint().width() > body->width()) {
        body->setText(wrap_message(message, *body));
    }
}

QPushButton* PanelDialog::add_actions(const QString& action, DefaultButton initial) {
    auto* buttons = new QHBoxLayout;
    auto* cancel = new QPushButton(QStringLiteral("取消"));
    auto* apply = new QPushButton(action);
    theme::set_variant(apply, QStringLiteral("primary"));
    buttons->addWidget(cancel, 1);
    buttons->addWidget(apply, 1);
    column_->addLayout(buttons);
    auto* default_button = initial == DefaultButton::Cancel ? cancel : apply;
    default_button->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    return apply;
}

void PanelDialog::alert(QWidget* parent, const QString& title, const QString& message) {
    PanelDialog dialog(title, message, parent);
    auto* ok = new QPushButton(QStringLiteral("确定"));
    theme::set_variant(ok, QStringLiteral("primary"));
    dialog.column_->addWidget(ok);
    ok->setDefault(true);
    connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
}

bool PanelDialog::confirm(QWidget* parent, const QString& title, const QString& message,
                          const QString& action) {
    PanelDialog dialog(title, message, parent);
    auto* apply = dialog.add_actions(action, DefaultButton::Cancel);
    connect(apply, &QPushButton::clicked, &dialog, &QDialog::accept);
    return dialog.exec() == QDialog::Accepted;
}

void PanelDialog::resizeEvent(QResizeEvent* event) {
    QDialog::resizeEvent(event);
    if (!isVisible() || !parentWidget()) {
        return;
    }
    // 切换算法会增减表单行数。让卡片上下展开，避免底部按钮滑出屏幕。
    const auto* owner = parentWidget()->window();
    const auto area = owner->screen()->availableGeometry();
    const int top = owner->mapToGlobal(owner->rect().center()).y() - height() / 2;
    move(x(), qBound(area.top(), top, qMax(area.top(), area.bottom() + 1 - height())));
}

int PanelDialog::exec() {
    if (!parentWidget()) {
        return QDialog::exec();
    }
    auto* owner = parentWidget()->window();
    QWidget shade(owner);
    shade.setObjectName("dialogShade");
    shade.setGeometry(owner->rect());
    shade.show();
    shade.raise();
    return QDialog::exec();
}

}  // namespace gui
