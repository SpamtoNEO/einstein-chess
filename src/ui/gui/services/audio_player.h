/// @file src/ui/gui/services/audio_player.h
/// @brief 管理 GUI 的循环配乐和一次性音效，播放位置由音频引擎推进。

#pragma once

#include <QObject>
#include <memory>

struct ma_engine;

namespace gui {

/// @brief 界面线程提交播放请求。引擎和资源数据在播放期间必须保持有效。
class AudioPlayer : public QObject {
public:
    /// @brief 借用已启动的引擎，直接从 Qt 资源打开音轨。
    explicit AudioPlayer(ma_engine& engine);
    ~AudioPlayer() override;

    /// @brief 主页和布阵共用一首曲子，进入或离开对局时交叉淡化。
    void set_in_game(bool in_game);
    /// @brief 开关配乐，不改变音效开关。
    void set_music_enabled(bool enabled);
    /// @brief 关闭时同时取消尚未响起的胜利提示。
    void set_effects_enabled(bool enabled);

    /// @brief 普通按钮的短反馈可以跨过页面切换。
    void press_button();
    /// @brief 双方掷骰共用同一段录音。
    void roll_dice();
    /// @brief 吃子用两次碰撞代替普通落子。玩家获胜时在落子之后播放提示。
    void move_piece(bool captured, bool won);

private:
    struct Tracks;
    std::unique_ptr<Tracks> tracks_;
    bool in_game_{false};
    bool music_enabled_{true};
    bool effects_enabled_{true};
};

}  // namespace gui
