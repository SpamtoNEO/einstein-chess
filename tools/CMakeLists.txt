# 离线工具只依赖棋规或 AI，不链接 Qt。
add_executable(einstein_train_ntuple ntuple_train.cpp)
target_link_libraries(einstein_train_ntuple PRIVATE einstein_ai einstein_core einstein_console einstein_warnings)

add_executable(einstein_build_endgame endgame_build.cpp)
target_link_libraries(einstein_build_endgame PRIVATE einstein_core einstein_console einstein_warnings)

# 每个构建目录独立生成。校验通过才替换成品，打包时保留可执行文件旁的 data 目录。
set(data_dir "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/data")
if(CMAKE_CONFIGURATION_TYPES)
    set(data_dir "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/data")
endif()
set(endgame "${data_dir}/endgame4.bin")
add_custom_command(OUTPUT "${endgame}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${data_dir}"
    COMMAND einstein_build_endgame "${endgame}.tmp"
    COMMAND ${CMAKE_COMMAND} -E rename "${endgame}.tmp" "${endgame}"
    DEPENDS einstein_build_endgame
    VERBATIM)
add_custom_target(einstein_endgame_table ALL DEPENDS "${endgame}")
