# einstein_storage：存档持久化（SQLite）。
# PUBLIC 依赖 core 和 ai：SavedGame 直接包含 core::Game 和 ai::PlayerConfig。
# PRIVATE 依赖 sqlite3：sqlite_wrapper.h 用前向声明隐藏了 sqlite3 头文件，
# 所以 sqlite3 只需链接给本库自身，不会传递给上层。
add_library(einstein_storage STATIC save_manager.cpp save_name.cpp save_codec.cpp sqlite_wrapper.cpp)
target_include_directories(einstein_storage PUBLIC ..)
target_link_libraries(einstein_storage PUBLIC einstein_core einstein_ai PRIVATE sqlite3 einstein_warnings)
