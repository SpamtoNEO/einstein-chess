/// @file src/ui/gui/views/menu_widget.cpp
/// @brief 搭主菜单页：标题、两个入口按钮与页脚版本号。
///
/// 纯界面搭建，没有状态机也不持有对局数据。颜色、字号、渐变全部交给 style.qss，
/// 本文件只负责控件顺序与间距；按钮的主次由 variant 属性区分（见 theme.h）。

#include "menu_widget.h"

#include <QFont>
#include <QFrame>
#include <QLabel>
#include <QVBoxLayout>

#include "theme.h"

namespace gui {

MenuWidget::MenuWidget(QWidget* parent) : QWidget(parent) {
    // 渐变背景写在 style.qss 的 #menuBackground 里，这里只提供 objectName。
    this->setObjectName("menuBackground");

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(48, 56, 48, 28);
    layout->setSpacing(0);

    auto* title = new QLabel(QStringLiteral("爱因斯坦棋"), this);
    title->setObjectName("menuTitle");
    title->setAlignment(Qt::AlignCenter);
    // 字距用 QFont 设置：QSS 不支持 letter-spacing，写进样式表会被静默忽略。
    QFont title_font = title->font();
    title_font.setLetterSpacing(QFont::AbsoluteSpacing, 8);
    title->setFont(title_font);

    auto* subtitle = new QLabel(QStringLiteral("EINSTEIN CHESS"), this);
    subtitle->setObjectName("menuSubtitle");
    subtitle->setAlignment(Qt::AlignCenter);
    QFont subtitle_font = subtitle->font();
    subtitle_font.setLetterSpacing(QFont::AbsoluteSpacing, 4);
    subtitle->setFont(subtitle_font);

    // 标题下的一小段琥珀色短横线：给居中的文字块一个视觉落点。
    auto* rule = new QFrame(this);
    rule->setObjectName("menuRule");
    rule->setFixedSize(56, 3);

    start_btn_ = new QPushButton(QStringLiteral("开始新游戏"), this);
    start_btn_->setFixedSize(260, 52);
    theme::set_variant(start_btn_, QStringLiteral("primary"));

    load_btn_ = new QPushButton(QStringLiteral("读取存档"), this);
    load_btn_->setFixedSize(260, 52);
    theme::set_variant(load_btn_, QStringLiteral("ghost"));

    // 页脚版本号：版本来自 CMake 的 PROJECT_VERSION，避免升级时源码里的数字过期。
    auto* version = new QLabel(
        QStringLiteral("v%1 · Made for C++ Course").arg(QStringLiteral(EINSTEIN_VERSION)), this);
    version->setObjectName("menuVersion");
    version->setAlignment(Qt::AlignCenter);

    // 上下两段弹簧把内容压在中间偏上，页脚单独贴底。
    layout->addStretch(3);
    layout->addWidget(title, 0, Qt::AlignHCenter);
    layout->addSpacing(8);
    layout->addWidget(subtitle, 0, Qt::AlignHCenter);
    layout->addSpacing(22);
    layout->addWidget(rule, 0, Qt::AlignHCenter);
    layout->addSpacing(40);
    layout->addWidget(start_btn_, 0, Qt::AlignHCenter);
    layout->addSpacing(12);
    layout->addWidget(load_btn_, 0, Qt::AlignHCenter);
    layout->addStretch(4);
    layout->addWidget(version, 0, Qt::AlignHCenter);

    // 只把点击转发成信号，弹窗与切页都不在这里做，交给 MainWindow。
    connect(start_btn_, &QPushButton::clicked, this, &MenuWidget::start_game_clicked);
    connect(load_btn_, &QPushButton::clicked, this, &MenuWidget::load_game_clicked);
}

}  // namespace gui
