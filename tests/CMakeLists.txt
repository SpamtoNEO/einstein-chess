# 目录与 CTest 标签一致。每个 C++ 测试可单独构建，额外依赖在对应组内声明。
function(add_cpp_test group name timeout)
    set(target test_${name})
    add_executable(${target} ${group}/${name}_test.cpp)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support)
    target_link_libraries(${target} PRIVATE einstein_warnings ${ARGN})
    add_test(NAME ${name} COMMAND ${target})
    set_tests_properties(${name} PROPERTIES LABELS ${group} TIMEOUT ${timeout})
endfunction()

# 脚本负责启动真实程序、提供输入并检查退出码和输出。
function(add_script_test group name timeout target script)
    add_test(NAME ${name}
             COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:${target}> ${ARGN}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/${group}/${script}_test.cmake)
    set_tests_properties(${name} PROPERTIES LABELS ${group} TIMEOUT ${timeout})
endfunction()

add_cpp_test(core core_rules 60 einstein_core)
target_sources(test_core_rules PRIVATE core/reference_rules.cpp)
add_cpp_test(core state_validation 30 einstein_core)
add_cpp_test(core game_state_guard 30 einstein_core)
add_cpp_test(core game_seed 30 einstein_core)
add_cpp_test(core game_history 30 einstein_core)
add_cpp_test(core fnv1a 30)
target_include_directories(test_fnv1a PRIVATE ${PROJECT_SOURCE_DIR}/src)

add_cpp_test(ai ai_search 120 einstein_ai)
target_include_directories(test_ai_search PRIVATE ${PROJECT_SOURCE_DIR}/tools)
target_sources(test_ai_search PRIVATE ai/race_cases.cpp ai/ntuple_cases.cpp ai/expectiminimax_cases.cpp)
add_cpp_test(ai endgame 60 einstein_ai)
add_cpp_test(ai ai_level 30 einstein_ai)
add_cpp_test(ai ai_baseline 30 einstein_ai)
add_cpp_test(ai ai_match 30 einstein_ai einstein_core)
target_include_directories(test_ai_match PRIVATE ${PROJECT_SOURCE_DIR}/benchmarks)
foreach(target IN ITEMS test_endgame test_ai_search test_ai_level test_ai_match)
    add_dependencies(${target} einstein_endgame_table)
endforeach()
add_script_test(ai ntuple_train_depth 90 einstein_train_ntuple ntuple_train_depth)
add_script_test(ai ntuple_train_validation 30 einstein_train_ntuple ntuple_train_validation)

add_cpp_test(botzone botzone_protocol 60 einstein_botzone_protocol)
add_dependencies(test_botzone_protocol einstein_endgame_table)
add_script_test(botzone botzone_process 30 einstein_botzone botzone_process)

add_cpp_test(storage save_format 60 einstein_storage)
add_cpp_test(storage save_history 60 einstein_storage)
add_cpp_test(storage storage_roundtrip 60 einstein_storage)
add_cpp_test(storage storage_bind 30 einstein_storage)

if(EINSTEIN_BUILD_GUI)
    # 离屏运行，串行执行以免多个动画和定时器互相干扰。
    function(add_gui_test name timeout)
        add_cpp_test(gui ${name} ${timeout} einstein_gui_lib ${ARGN})
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                                               RESOURCE_LOCK qt_gui)
    endfunction()

    add_gui_test(board_geometry 60)
    add_gui_test(gui_start_guard 30)
    add_gui_test(toast_fade 60)
    add_gui_test(dice_widget 60)
    add_gui_test(gui_audio 60 einstein_audio_resources miniaudio)
    add_gui_test(gui_style 60)
    foreach(name IN ITEMS gui_reconcile gui_status gui_game_widget gui_setup gui_dialogs gui_opponent)
        add_gui_test(${name} 60)
        add_dependencies(test_${name} einstein_endgame_table)
    endforeach()
endif()

add_cpp_test(cli parse_integer 30 einstein_parse)
add_cpp_test(cli menu_input 30 einstein_parse)
add_cpp_test(cli parse_args 30 einstein_parse)
add_script_test(cli benchmark_cli 30 einstein_benchmark benchmark_cli)
add_script_test(cli match_cli 60 einstein_match match_cli)
foreach(name IN ITEMS cli_lifecycle cli_session cli_args cli_flow)
    add_script_test(cli ${name} 30 einstein_cli ${name})
endforeach()

# 测试脚本在独立目录中调用辅助程序创建样本库。
add_executable(make_broken_save_db cli/make_broken_save_db.cpp)
target_link_libraries(make_broken_save_db PRIVATE sqlite3 einstein_warnings)
add_executable(make_endgame_save cli/make_endgame_save.cpp)
target_link_libraries(make_endgame_save PRIVATE einstein_storage einstein_warnings)
add_script_test(cli cli_broken_db 30 einstein_cli cli_broken_db
                -DHELPER=$<TARGET_FILE:make_broken_save_db>)
add_script_test(cli cli_endgame 30 einstein_cli cli_endgame
                -DHELPER=$<TARGET_FILE:make_endgame_save>)
add_script_test(cli cli_eof_after_ai 30 einstein_cli cli_endgame
                -DHELPER=$<TARGET_FILE:make_endgame_save> -DAI_WIN=ON)
