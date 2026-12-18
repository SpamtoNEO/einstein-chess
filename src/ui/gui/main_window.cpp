/// @file src/ui/gui/main_window.cpp
/// @brief 在主页、布阵和对局之间切换，开局或读档成功后才展示对局。

#include "main_window.h"

#include <QAction>
#include <QApplication>
#include <QEvent>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <exception>
#include <optional>
#include <utility>

#include "ai/opponent.h"
#include "components/window_actions.h"
#include "dialogs/help_dialog.h"
#include "dialogs/panel_dialog.h"
#include "dialogs/save_load_dialog.h"
#include "services/audio_player.h"
#include "storage/save_manager.h"
#include "views/game_widget.h"
#include "views/menu_widget.h"
#include "views/setup_widget.h"

namespace gui {

MainWindow::MainWindow(QWidget* parent, AudioPlayer* audio)
    : QWidget(parent), display_(new QAction(QStringLiteral("全屏"), this)), audio_(audio) {
    setObjectName("appRoot");
    resize(1000, 720);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* pages = new QStackedWidget(this);
    layout->addWidget(pages);
    display_->setShortcut(Qt::Key_F11);
    addAction(display_);
    connect(display_, &QAction::triggered, this, [this] {
        if (isFullScreen()) {
            showNormal();
        } else {
            showFullScreen();
        }
    });

    WindowActions actions;
    actions.display = display_;
    actions.help = new QAction(QStringLiteral("帮助"), this);
    actions.help->setShortcut(Qt::Key_F1);
    addAction(actions.help);
    if (audio) {
        const auto toggle = [this, audio](const QString& text, auto set_enabled) {
            auto* action = new QAction(text, this);
            action->setCheckable(true);
            action->setChecked(true);
            connect(action, &QAction::toggled, audio, set_enabled);
            return action;
        };
        actions.music = toggle(QStringLiteral("音乐"), &AudioPlayer::set_music_enabled);
        actions.effects = toggle(QStringLiteral("音效"), &AudioPlayer::set_effects_enabled);
    }
    auto* menu = new MenuWidget(pages, actions);
    auto* setup = new SetupWidget(pages, actions);
    auto* game = new GameWidget(pages, actions);
    pages->addWidget(menu);
    pages->addWidget(setup);
    pages->addWidget(game);

    connect(actions.help, &QAction::triggered, this, [this, pages, game, setup] {
        if (pages->currentWidget() == game) {
            game->show_help();
            return;
        }
        const auto topic =
            pages->currentWidget() == setup ? HelpDialog::Topic::Setup : HelpDialog::Topic::Play;
        HelpDialog dialog(this, topic);
        dialog.exec();
    });

    if (audio) {
        qApp->installEventFilter(this);
        connect(pages, &QStackedWidget::currentChanged, audio,
                [audio, pages, game]() { audio->set_in_game(pages->currentWidget() == game); });
        connect(game, &GameWidget::dice_rolled, audio, &AudioPlayer::roll_dice);
        connect(game, &GameWidget::piece_moved, audio, &AudioPlayer::move_piece);
    }

    const auto home = [pages, menu]() { pages->setCurrentWidget(menu); };
    connect(setup, &SetupWidget::back_requested, this, home);
    connect(game, &GameWidget::exit_to_menu, this, home);
    connect(menu, &MenuWidget::start_game_clicked, this, [pages, setup]() {
        setup->begin_setup();
        pages->setCurrentWidget(setup);
    });
    connect(setup, &SetupWidget::game_requested, this,
            [this, pages, game](core::Side side, const core::Board::Layout& pieces,
                                const ai::PlayerConfig& opponent) {
                run_guarded_start(
                    [&]() {
                        ai::prepare_opponent(opponent);
                        game->start_new_game(side, pieces, opponent);
                        pages->setCurrentWidget(game);
                    },
                    [this](const QString& message) {
                        PanelDialog::alert(this, QStringLiteral("开局失败"), message);
                    });
            });

    connect(menu, &MenuWidget::load_game_clicked, this, [this, pages, game]() {
        // 对话框构造时就会打开数据库，所以整段（含构造）都在 try 内，
        // 避免异常穿出 Qt 事件循环把进程直接终止。
        try {
            SaveLoadDialog dialog(std::nullopt, this);
            if (dialog.exec() != QDialog::Accepted) {
                return;
            }
            const auto name = dialog.get_selected_name();
            if (!name) {
                return;
            }
            // 每次新建：数据库连接的生命周期就锁在这个 lambda 里。
            storage::SaveManager save_manager(storage::kDefaultDbPath);
            auto saved = save_manager.load_game(*name);

            if (saved) {
                if (saved->game.get_state().phase != core::Phase::GameOver) {
                    ai::prepare_opponent(saved->opponent);
                }
                game->load_game(std::move(saved->game), std::move(saved->opponent));
                pages->setCurrentWidget(game);
            } else {
                // 记录可能在对话框打开后已被删除，所以查不到不算异常。
                PanelDialog::alert(this, QStringLiteral("读取失败"),
                                   QStringLiteral("找不到该存档。"));
            }
        } catch (const std::exception& e) {
            // 数据库打不开或反序列化对损坏数据抛异常，报错并留在菜单页。
            PanelDialog::alert(this, QStringLiteral("读取失败"), QString::fromUtf8(e.what()));
        }
    });
}

void MainWindow::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) {
        display_->setText(isFullScreen() ? QStringLiteral("窗口") : QStringLiteral("全屏"));
    }
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::Show) {
        return QWidget::eventFilter(watched, event);
    }
    auto* button = qobject_cast<QPushButton*>(watched);
    if (!button || button->property("hasOwnSound").toBool()) {
        return false;
    }

    // 对话框按需创建，沿父控件找到所属主窗口。切页会再次显示按钮，只连接一次。
    // pressed 比打开模态窗口的 clicked 更早，鼠标和键盘都能触发。
    for (auto* owner = button->parentWidget(); owner; owner = owner->parentWidget()) {
        if (owner == this) {
            connect(button, &QPushButton::pressed, audio_, &AudioPlayer::press_button,
                    Qt::UniqueConnection);
            break;
        }
    }
    return false;
}

}  // namespace gui
