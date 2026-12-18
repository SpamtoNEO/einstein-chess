/// @file src/ui/gui/views/menu_widget.cpp
/// @brief 主页摆放游戏标题、两个入口和带棋盘的插图。

#include "menu_widget.h"

#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "theme.h"

namespace gui {

namespace {

// 棋子编号与盘面固化在同一张透明图中，窗口变化时按比例缩放整张插图。
class MenuArt final : public QLabel {
public:
    MenuArt() {
        setAlignment(Qt::AlignCenter);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QLabel::resizeEvent(event);
        const auto scale = devicePixelRatioF();
        auto image =
            original_.scaled(size() * scale, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        image.setDevicePixelRatio(scale);
        setPixmap(image);
    }

private:
    QPixmap original_{QStringLiteral(":/art/menu-board.png")};
};

}  // namespace

MenuWidget::MenuWidget(QWidget* parent, const WindowActions& actions) : QWidget(parent) {
    setObjectName(QStringLiteral("menuBackground"));
    setAttribute(Qt::WA_StyledBackground);
    auto* page = new QVBoxLayout(this);
    page->setContentsMargins(30, 20, 22, 22);
    auto* header = new QHBoxLayout;
    header->setSpacing(16);
    header->addStretch();
    actions.add_to(*header);
    page->addLayout(header);
    auto* main = new QHBoxLayout;
    auto* menu = new QVBoxLayout;
    menu->setSpacing(0);
    menu->addStretch();

    auto* title = new QLabel(QStringLiteral("爱因斯坦棋"));
    title->setObjectName(QStringLiteral("menuTitle"));
    auto font = title->font();
    font.setLetterSpacing(QFont::AbsoluteSpacing, 4);
    title->setFont(font);
    menu->addWidget(title, 0, Qt::AlignHCenter);
    menu->addSpacing(12);
    auto* line = new QHBoxLayout;
    line->setSpacing(12);
    auto* subtitle = new QLabel(QStringLiteral("EINSTEIN CHESS"));
    subtitle->setObjectName(QStringLiteral("menuSubtitle"));
    auto small = subtitle->font();
    small.setLetterSpacing(QFont::AbsoluteSpacing, 4);
    subtitle->setFont(small);
    const auto make_rule = []() {
        auto* rule = new QFrame;
        rule->setFixedSize(30, 1);
        rule->setObjectName(QStringLiteral("menuRule"));
        return rule;
    };
    line->addWidget(make_rule());
    line->addWidget(subtitle);
    line->addWidget(make_rule());
    menu->addLayout(line);
    line->setAlignment(Qt::AlignHCenter);
    menu->addSpacing(50);

    auto* start =
        new QPushButton(QIcon(QStringLiteral(":/art/play.png")), QStringLiteral("开始新游戏"));
    auto* load =
        new QPushButton(QIcon(QStringLiteral(":/art/folder.png")), QStringLiteral("读取存档"));
    theme::set_variant(start, QStringLiteral("primary"));
    for (auto* button : {start, load}) {
        button->setFixedSize(260, 50);
        button->setIconSize(QSize(20, 20));
        menu->addWidget(button, 0, Qt::AlignHCenter);
        menu->addSpacing(14);
    }
    auto* exit_button = new QPushButton(QStringLiteral("退出游戏"));
    theme::set_variant(exit_button, QStringLiteral("link"));
    menu->addWidget(exit_button, 0, Qt::AlignHCenter);
    connect(exit_button, &QPushButton::clicked, this, [this] { window()->close(); });
    menu->addStretch();
    main->addLayout(menu, 44);
    main->addWidget(new MenuArt, 56);
    page->addLayout(main, 1);

    auto* version = new QLabel(
        QStringLiteral("v%1 · Made for C++ Course").arg(QStringLiteral(EINSTEIN_VERSION)));
    version->setObjectName(QStringLiteral("menuVersion"));
    page->addWidget(version, 0, Qt::AlignHCenter);
    connect(start, &QPushButton::clicked, this, &MenuWidget::start_game_clicked);
    connect(load, &QPushButton::clicked, this, &MenuWidget::load_game_clicked);
}

}  // namespace gui
