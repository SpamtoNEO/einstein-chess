find_package(Qt6 REQUIRED COMPONENTS Widgets)

# 界面逻辑单独做成静态库：可执行文件与 tests/ 下的回归测试共用同一份对象，
# 测试不必重复编译一遍界面源码（Q_OBJECT 的 moc 也只生成一次）。
add_library(einstein_gui_lib STATIC
    ai_worker.cpp
    main_window.cpp

    views/menu_widget.cpp
    views/game_widget.cpp

    components/board_widget.cpp
    components/dice_widget.cpp
    components/result_overlay.cpp
    components/toast_widget.cpp

    dialogs/setup_dialog.cpp
    dialogs/opponent_dialog.cpp
    dialogs/save_load_dialog.cpp
)

# 把本目录加入 include 路径，源码里才能按 "views/xxx.h" 等相对路径包含。
# PUBLIC：链接本库的测试同样需要这些头文件。
target_include_directories(einstein_gui_lib PUBLIC .)

# 版本号只在 CMake 里维护，菜单页通过编译定义读取，避免源码里再硬编码一份。
target_compile_definitions(einstein_gui_lib PRIVATE EINSTEIN_VERSION="${PROJECT_VERSION}")

target_link_libraries(einstein_gui_lib
    PUBLIC einstein_core einstein_ai einstein_storage Qt6::Widgets
    PRIVATE einstein_warnings
)

set_target_properties(einstein_gui_lib PROPERTIES AUTOMOC ON)

add_executable(einstein_gui main_gui.cpp resources.qrc)

# Windows 的文件图标来自 PE 资源（app.rc 里的 IDI_ICON1），与 qrc 是两套机制：
# qrc 供运行时 QIcon 取图，.rc 供资源管理器在还没运行程序时显示图标。
# 其他平台没有这个资源格式，用生成器表达式挡住。
target_sources(einstein_gui PRIVATE $<$<PLATFORM_ID:Windows>:app.rc>)

target_link_libraries(einstein_gui PRIVATE einstein_gui_lib einstein_warnings)

# 直接把资源编入可执行文件，避免静态库中没有显式引用的资源对象被链接器丢弃。
set_target_properties(einstein_gui PROPERTIES AUTORCC ON)

# Release 使用 Windows GUI 子系统，双击启动时不弹出控制台窗口；
# Debug 仍保持 Console 子系统，便于查看日志和调试输出。
# 生成器表达式让单配置（MinGW Makefiles）与多配置生成器都能正确判断配置。
set_target_properties(einstein_gui PROPERTIES WIN32_EXECUTABLE "$<CONFIG:Release>")
