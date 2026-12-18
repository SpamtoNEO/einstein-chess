/// @file src/ui/gui/dialogs/panel_dialog.cpp
/// @brief 统一卡片标题、边距和遮罩的生命周期。

#include "panel_dialog.h"

#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QTextOption>
#include <QVBoxLayout>

#include "theme.h"

namespace gui {

namespace {

class DialogShade final : public QWidget {
public:
    explicit DialogShade(QWidget* owner) : QWidget(owner) {
        setObjectName(QStringLiteral("dialogShade"));
        setAttribute(Qt::WA_StyledBackground);
        setProperty("nested", qobject_cast<QDialog*>(owner) != nullptr);
        setGeometry(owner->rect());
        owner->installEventFilter(this);
        show();
        raise();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == parentWidget() && event->type() == QEvent::Resize) {
            setGeometry(parentWidget()->rect());
        }
        return QWidget::eventFilter(watched, event);
    }
};

}  // namespace

PanelDialog::PanelDialog(const QString& title, int width, QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint) {
    setWindowTitle(title);
    auto available = (parent ? parent->screen() : screen())->availableGeometry().size();
    if (parent && parent->isVisible() && !qobject_cast<QDialog*>(parent->window())) {
        available = available.boundedTo(parent->window()->size());
    }
    setFixedWidth(qMin(width, available.width()));
    setMaximumHeight(available.height());
    setAttribute(Qt::WA_TranslucentBackground);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* panel = new QFrame;
    panel->setObjectName(QStringLiteral("dialogPanel"));
    outer->addWidget(panel);
    column_ = new QVBoxLayout(panel);
    column_->setContentsMargins(24, 22, 24, 24);
    column_->setSpacing(12);
    auto* heading = new QLabel(title);
    heading->setObjectName(QStringLiteral("dialogTitle"));
    column_->addWidget(heading);
}

PanelDialog::PanelDialog(const QString& title, const QString& message, QWidget* parent)
    : PanelDialog(title, 388, parent) {
    auto* body = new QLabel;
    body->setTextFormat(Qt::PlainText);
    body->setText(message);
    body->setWordWrap(true);
    body->setTextInteractionFlags(Qt::TextSelectableByMouse);
    column_->addWidget(body);
    layout()->activate();
    column_->activate();
    if (body->minimumSizeHint().width() <= body->width() &&
        body->heightForWidth(body->width()) <= maximumHeight() / 2) {
        return;
    }
    // 连续的文件名可能比整张卡片还宽。软换行保留原文，复制路径时不会多出换行符。
    delete body;
    auto* details = new QPlainTextEdit(message);
    details->setReadOnly(true);
    details->setFocusPolicy(Qt::ClickFocus);
    details->setTabChangesFocus(true);
    details->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    column_->addWidget(details);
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

int PanelDialog::exec() {
    if (!parentWidget()) {
        return QDialog::exec();
    }
    DialogShade shade(parentWidget()->window());
    return QDialog::exec();
}

}  // namespace gui
