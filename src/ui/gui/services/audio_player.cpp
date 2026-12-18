/// @file src/ui/gui/services/audio_player.cpp
/// @brief 从内存解码音轨，用同一台设备混合配乐与音效。

#include "audio_player.h"

#include <miniaudio.h>

#include <QDebug>
#include <QFile>

namespace gui {
namespace {

constexpr auto kSoundFlags = MA_SOUND_FLAG_NO_SPATIALIZATION | MA_SOUND_FLAG_NO_PITCH;
constexpr int kCrossfadeMs = 600;
constexpr int kVictoryDelayMs = 260;

// 解码器借用压缩数据，播放节点又借用解码器。即使某一段打不开，其他音轨仍可用。
class Clip {
public:
    Clip(ma_engine& engine, const QString& path, float volume = 1.0f, bool loop = false) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            qWarning() << "无法读取音频" << path << file.errorString();
            return;
        }
        bytes_ = file.readAll();
        const auto config = ma_decoder_config_init(ma_format_f32, ma_engine_get_channels(&engine),
                                                   ma_engine_get_sample_rate(&engine));
        auto result = ma_decoder_init_memory(
            bytes_.constData(), static_cast<std::size_t>(bytes_.size()), &config, &decoder_);
        if (result == MA_SUCCESS) {
            result =
                ma_sound_init_from_data_source(&engine, &decoder_, kSoundFlags, nullptr, &sound_);
            if (result != MA_SUCCESS) {
                ma_decoder_uninit(&decoder_);
            }
        }
        if (result != MA_SUCCESS) {
            qWarning() << "无法播放音频" << path << ma_result_description(result);
            return;
        }
        ready_ = true;
        ma_sound_set_looping(&sound_, loop);
        ma_sound_set_volume(&sound_, volume);
    }

    Clip(const Clip&) = delete;
    Clip& operator=(const Clip&) = delete;

    ~Clip() {
        if (ready_) {
            ma_sound_uninit(&sound_);
            ma_decoder_uninit(&decoder_);
        }
    }

    void play(int delay_ms = 0) {
        if (ready_) {
            ma_sound_seek_to_pcm_frame(&sound_, 0);
            ma_sound_set_start_time_in_milliseconds(
                &sound_,
                ma_engine_get_time_in_milliseconds(ma_sound_get_engine(&sound_)) + delay_ms);
            ma_sound_start(&sound_);
        }
    }

    void stop() {
        if (ready_) {
            ma_sound_stop(&sound_);
        }
    }

    void fade(bool active) {
        if (!ready_) {
            return;
        }
        if (active) {
            // 快速返回再开局时，撤销上一次淡出安排的停止时间。
            const bool playing = ma_sound_is_playing(&sound_);
            ma_sound_reset_stop_time(&sound_);
            ma_sound_set_fade_in_milliseconds(&sound_, playing ? -1.0f : 0.0f, 1.0f, kCrossfadeMs);
            ma_sound_start(&sound_);
        } else if (ma_sound_is_playing(&sound_)) {
            ma_sound_stop_with_fade_in_milliseconds(&sound_, kCrossfadeMs);
        }
    }

private:
    QByteArray bytes_;
    ma_decoder decoder_{};
    ma_sound sound_{};
    bool ready_{false};
};

}  // namespace

struct AudioPlayer::Tracks {
    explicit Tracks(ma_engine& engine)
        : menu(engine, QStringLiteral(":/audio/menu.mp3"), 0.36f, true),
          game(engine, QStringLiteral(":/audio/game.mp3"), 0.20f, true),
          button(engine, QStringLiteral(":/audio/button.wav")),
          dice(engine, QStringLiteral(":/audio/dice.wav")),
          move(engine, QStringLiteral(":/audio/move.wav")),
          capture(engine, QStringLiteral(":/audio/capture.wav")),
          victory(engine, QStringLiteral(":/audio/victory.wav")) {
        // 有些无线耳机会在两手棋之间休眠，导致下一次短音效被截掉。
        // 只开音效时使用 20 kHz、-80 dBFS 的微弱信号，全部关闭时不保活。
        constexpr int kFrequency = 20000;
        const auto rate = ma_engine_get_sample_rate(&engine);
        if (rate <= 2 * kFrequency) {
            return;
        }
        const auto config =
            ma_waveform_config_init(ma_format_f32, ma_engine_get_channels(&engine), rate,
                                    ma_waveform_type_sine, 0.0001, kFrequency);
        if (ma_waveform_init(&config, &tone) != MA_SUCCESS) {
            return;
        }
        has_tone = ma_sound_init_from_data_source(&engine, &tone, kSoundFlags, nullptr,
                                                  &keep_alive) == MA_SUCCESS;
        if (!has_tone) {
            ma_waveform_uninit(&tone);
        }
    }

    ~Tracks() {
        if (has_tone) {
            ma_sound_uninit(&keep_alive);
            ma_waveform_uninit(&tone);
        }
    }

    void keep_awake(bool enable) {
        if (!has_tone) {
            return;
        }
        if (enable) {
            ma_sound_start(&keep_alive);
        } else {
            ma_sound_stop(&keep_alive);
        }
    }

    void stop_game_effects() {
        dice.stop();
        move.stop();
        capture.stop();
        victory.stop();
    }

    Clip menu, game, button, dice, move, capture, victory;
    ma_waveform tone{};
    ma_sound keep_alive{};
    bool has_tone{false};
};

AudioPlayer::AudioPlayer(ma_engine& engine) : tracks_(std::make_unique<Tracks>(engine)) {
    tracks_->menu.fade(true);
}

AudioPlayer::~AudioPlayer() = default;

void AudioPlayer::set_in_game(bool in_game) {
    if (in_game_ == in_game) {
        return;
    }
    in_game_ = in_game;
    tracks_->stop_game_effects();
    if (music_enabled_) {
        tracks_->menu.fade(!in_game);
        tracks_->game.fade(in_game);
    }
}

void AudioPlayer::set_music_enabled(bool enabled) {
    music_enabled_ = enabled;
    (in_game_ ? tracks_->game : tracks_->menu).fade(enabled);
    tracks_->keep_awake(!enabled && effects_enabled_);
}

void AudioPlayer::set_effects_enabled(bool enabled) {
    effects_enabled_ = enabled;
    if (!enabled) {
        tracks_->button.stop();
        tracks_->stop_game_effects();
    }
    tracks_->keep_awake(!music_enabled_ && enabled);
}

void AudioPlayer::press_button() {
    if (effects_enabled_) {
        tracks_->button.play();
    }
}

void AudioPlayer::roll_dice() {
    if (effects_enabled_) {
        tracks_->dice.play();
    }
}

void AudioPlayer::move_piece(bool captured, bool won) {
    if (effects_enabled_) {
        (captured ? tracks_->capture : tracks_->move).play();
        if (won) {
            tracks_->victory.play(kVictoryDelayMs);
        }
    }
}

}  // namespace gui
