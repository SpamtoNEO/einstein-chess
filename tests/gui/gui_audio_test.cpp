/// @file tests/gui/gui_audio_test.cpp
/// @brief 用程序内置的音轨离线混音，检查切页与开关对实际输出的影响。

#include <miniaudio.h>

#include <QApplication>
#include <QKeyEvent>
#include <QPushButton>
#include <QScopeGuard>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include "dialogs/save_load_dialog.h"
#include "gui_fixture.h"
#include "main_window.h"
#include "qt_wait.h"
#include "services/audio_player.h"
#include "test_directory.h"
#include "test_support.h"
#include "views/game_widget.h"
#include "views/setup_widget.h"

using test_support::expect;
using test_support::find_button;

namespace {

// 每次推进 10 ms，返回整段的最大振幅。保活信号比最轻的配乐还小两个数量级。
float peak(ma_engine& engine, int ms) {
    std::array<float, 480 * 2> frames{};
    float result = 0;
    for (int elapsed = 0; elapsed < ms; elapsed += 10) {
        if (ma_engine_read_pcm_frames(&engine, frames.data(), frames.size() / 2, nullptr) !=
            MA_SUCCESS) {
            expect(false, "音频引擎能输出采样");
            break;
        }
        for (float sample : frames) {
            result = std::max(result, std::abs(sample));
        }
    }
    return result;
}

// 单独打开音效，直接检查控件触发的声音，避免把配乐当成按钮声。
void check_buttons(ma_engine& engine, gui::AudioPlayer& audio) {
    gui::MainWindow window(nullptr, &audio);
    window.show();
    QApplication::processEvents();
    audio.set_music_enabled(false);
    peak(engine, 1000);
    auto* start = find_button(window, QStringLiteral("开始新游戏"));
    auto* setup = window.findChild<gui::SetupWidget*>();
    auto* game = window.findChild<gui::GameWidget*>();
    auto* random = setup ? setup->findChild<QPushButton*>(QStringLiteral("random")) : nullptr;
    if (!start || !game || !random) {
        expect(false, "可以从主页通过布阵进入对局");
        return;
    }
    start->click();
    expect(peak(engine, 100) > 0.01f, "点击主页按钮有声音");
    random->click();
    auto* play = find_button(*setup, QStringLiteral("按默认布阵开局"));
    auto* roll = find_button(*game, QStringLiteral("掷骰子"));
    if (!play || !roll) {
        expect(false, "能找到开局和掷骰按钮");
        return;
    }
    play->click();
    expect(test_support::wait_until([&] { return game->isVisible(); }, 5000, "随机对手开局") &&
               peak(engine, 100) > 0.01f,
           "进入对局不会截断开局按钮声");
    expect(roll->isEnabled(), "轮到玩家掷骰");
    roll->click();
    expect(peak(engine, 100) < 0.001f, "掷骰按钮不叠加普通按钮声");

    gui::SaveLoadDialog dialog(std::nullopt, &window);
    dialog.show();
    auto* cancel = find_button(dialog, QStringLiteral("取消"));
    if (!cancel) {
        expect(false, "临时对话框有取消按钮");
        return;
    }
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    QKeyEvent up(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
    QApplication::sendEvent(cancel, &down);
    QApplication::sendEvent(cancel, &up);
    expect(!dialog.isVisible() && peak(engine, 100) > 0.01f, "键盘激活弹窗按钮也有反馈");
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const test_support::TestDirectory sandbox;
    auto config = ma_engine_config_init();
    config.noDevice = MA_TRUE;
    config.channels = 2;
    config.sampleRate = 48000;
    ma_engine engine;
    if (ma_engine_init(&config, &engine) != MA_SUCCESS) {
        expect(false, "创建离线音频引擎");
        return test_support::finish();
    }
    const auto cleanup = qScopeGuard([&]() { ma_engine_uninit(&engine); });
    gui::AudioPlayer audio(engine);
    expect(peak(engine, 1500) > 0.01f, "主页有配乐");
    audio.set_in_game(true);
    peak(engine, 1000);
    expect(peak(engine, 1000) > 0.01f, "主页淡出后仍有对局配乐");
    audio.set_in_game(false);
    peak(engine, 100);
    audio.set_in_game(true);
    peak(engine, 1000);
    expect(peak(engine, 1000) > 0.01f, "快速往返不会让上次淡出停掉当前配乐");
    audio.set_music_enabled(false);
    peak(engine, 1000);
    const float quiet = peak(engine, 100);
    expect(quiet > 0 && quiet < 0.001f, "单独开启音效时有微弱保活信号");
    audio.roll_dice();
    expect(peak(engine, 500) > 0.01f, "关掉音乐仍能听到掷骰");
    audio.move_piece(false, false);
    expect(peak(engine, 500) > 0.01f, "普通落子有声音");
    expect(peak(engine, 500) < 0.001f, "普通落子不会播放胜利提示");
    audio.move_piece(true, true);
    expect(peak(engine, 200) > 0.01f, "吃子有碰撞声");
    peak(engine, 300);
    expect(peak(engine, 500) > 0.01f, "赢棋后接上胜利提示");
    audio.set_in_game(false);
    expect(peak(engine, 500) < 0.001f, "返回主页打断上一局的提示，音乐仍关着");
    audio.set_in_game(true);
    audio.move_piece(false, true);
    peak(engine, 50);
    audio.set_effects_enabled(false);
    audio.press_button();
    audio.roll_dice();
    audio.move_piece(true, true);
    expect(peak(engine, 1000) == 0, "全部关闭后取消待播提示和保活，也不接受新音效");
    audio.set_music_enabled(true);
    expect(peak(engine, 1500) > 0.01f, "单独恢复配乐");
    audio.set_in_game(false);
    audio.set_effects_enabled(true);
    check_buttons(engine, audio);
    return test_support::finish();
}
