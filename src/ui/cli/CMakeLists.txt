add_executable(einstein_cli main_cli.cpp cli_options.cpp opponent_menu.cpp save_menu.cpp)
target_link_libraries(einstein_cli PRIVATE
    einstein_core einstein_storage einstein_ai einstein_console einstein_warnings)
