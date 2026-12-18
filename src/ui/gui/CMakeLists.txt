find_package(Qt6 REQUIRED COMPONENTS Widgets)

# 界面逻辑单独做成静态库：可执行文件与 tests/ 下的回归测试共用同一份对象，
# 测试不必重复编译一遍界面源码（Q_OBJECT 的 moc 也只生成一次）。
add_library(einstein_gui_lib STATIC
    main_window.cpp
    theme.cpp

    services/ai_worker.cpp
    services/audio_player.cpp

    views/menu_widget.cpp
    views/setup_widget.cpp
    views/game_widget.cpp

    components/board_art.cpp
    components/board_widget.cpp
    components/setup_board.cpp
    components/opponent_editor.cpp
    components/dice_widget.cpp
    components/move_history.cpp
    components/result_overlay.cpp
    components/toast_widget.cpp

    dialogs/panel_dialog.cpp
    dialogs/help_dialog.cpp
    dialogs/save_load_dialog.cpp
)

# 把本目录加入 include 路径，源码里才能按 "views/xxx.h" 等相对路径包含。
# PUBLIC：链接本库的测试同样需要这些头文件。
target_include_directories(einstein_gui_lib PUBLIC .)

# 版本号只在 CMake 里维护，菜单页通过编译定义读取，避免源码里再硬编码一份。
target_compile_definitions(einstein_gui_lib PRIVATE EINSTEIN_VERSION="${PROJECT_VERSION}")

target_link_libraries(einstein_gui_lib
    PUBLIC einstein_core einstein_ai einstein_storage Qt6::Widgets
    PRIVATE einstein_warnings miniaudio
)

set_target_properties(einstein_gui_lib PROPERTIES AUTOMOC ON)

# 图片和样式只编译一次。把资源对象直接交给程序和 GUI 测试，避免静态库丢弃注册代码。
add_library(einstein_gui_resources OBJECT resources/resources.qrc)
set_target_properties(einstein_gui_resources PROPERTIES AUTORCC ON)
target_link_libraries(einstein_gui_resources PRIVATE Qt6::Widgets)
target_sources(einstein_gui_lib INTERFACE $<TARGET_OBJECTS:einstein_gui_resources>)

# 音频只链接到正式程序和播放测试，其他界面测试无需携带整套配乐。
add_library(einstein_audio_resources OBJECT resources/audio.qrc)
set_target_properties(einstein_audio_resources PROPERTIES AUTORCC ON)
target_link_libraries(einstein_audio_resources PRIVATE Qt6::Widgets)

add_executable(einstein_gui main_gui.cpp)

# Windows 的文件图标来自 PE 资源（app.rc 里的 IDI_ICON1），与 qrc 是两套机制：
# qrc 供运行时 QIcon 取图，.rc 供资源管理器在还没运行程序时显示图标。
# 其他平台没有这个资源格式，用生成器表达式挡住。
target_sources(einstein_gui PRIVATE $<$<PLATFORM_ID:Windows>:resources/app.rc>)

target_link_libraries(einstein_gui PRIVATE einstein_gui_lib einstein_audio_resources miniaudio einstein_warnings)

# Release 使用 Windows GUI 子系统，双击启动时不弹出控制台窗口；
# Debug 仍保持 Console 子系统，便于查看日志和调试输出。
# 生成器表达式让单配置（MinGW Makefiles）与多配置生成器都能正确判断配置。
set_target_properties(einstein_gui PROPERTIES WIN32_EXECUTABLE "$<CONFIG:Release>")
