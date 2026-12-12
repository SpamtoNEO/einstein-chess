# 回归测试：覆盖核心规则、状态校验、存储、CLI、Botzone 与 GUI 的可自动化断言。
# 图形用例统一在 offscreen 平台上跑，无显示器的 CI 环境同样可用。
#
# C++ 用例由 einstein_add_test 注册。需要传入程序路径和输入文件的脚本用例
# 直接用 add_test 注册。写数据库的用例使用独立目录或文件名，避免并行时互相覆盖。

include(CMakeParseArguments)

# einstein_add_test(<测试名> <可执行目标>
#                   [TIMEOUT <秒>]
#                   [LABEL <标签>...]
#                   [ENVIRONMENT <变量=值>...]
#                   [RESOURCE_LOCK <资源名>]
#                   [WORKING_DIRECTORY <目录>])
#
# 默认超时 60 秒：任何一个用例卡死时 CTest 会杀掉进程并判失败，
# 而不是让整条 ctest 永远挂住。LABEL 供 `ctest -L gui` 之类的子集运行使用。
function(einstein_add_test name target)
    cmake_parse_arguments(TEST "" "TIMEOUT;RESOURCE_LOCK;WORKING_DIRECTORY"
                          "LABEL;ENVIRONMENT" ${ARGN})

    if(NOT TEST_TIMEOUT)
        set(TEST_TIMEOUT 60)
    endif()

    add_test(NAME ${name} COMMAND ${target})
    set_tests_properties(${name} PROPERTIES TIMEOUT ${TEST_TIMEOUT})

    if(TEST_LABEL)
        set_tests_properties(${name} PROPERTIES LABELS "${TEST_LABEL}")
    endif()
    if(TEST_ENVIRONMENT)
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "${TEST_ENVIRONMENT}")
    endif()
    if(TEST_RESOURCE_LOCK)
        set_tests_properties(${name} PROPERTIES RESOURCE_LOCK "${TEST_RESOURCE_LOCK}")
    endif()
    if(TEST_WORKING_DIRECTORY)
        set_tests_properties(${name} PROPERTIES WORKING_DIRECTORY "${TEST_WORKING_DIRECTORY}")
    endif()
endfunction()

# GUI 用例依赖 einstein_gui_lib；-DEINSTEIN_BUILD_GUI=OFF 时整个目录不会被加入，
# 这里必须跳过，否则测试配置阶段会引用不存在的 target。
if(EINSTEIN_BUILD_GUI)
    add_executable(test_board_geometry board_geometry_test.cpp)
    target_link_libraries(test_board_geometry PRIVATE einstein_gui_lib einstein_warnings)
    # Qt 的 offscreen 平台插件不需要显示器；RESOURCE_LOCK 让 GUI 用例串行，
    # 避免并行时互相抢 CPU 把动画/定时器断言拖到超时。
    einstein_add_test(board_geometry test_board_geometry
                      TIMEOUT 60 LABEL gui
                      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                      RESOURCE_LOCK qt_gui)
endif()

add_executable(test_core_rules core_rules_test.cpp reference_rules.cpp)
target_link_libraries(test_core_rules PRIVATE einstein_core einstein_warnings)
einstein_add_test(core_rules test_core_rules TIMEOUT 60 LABEL core)

add_executable(test_state_validation state_validation_test.cpp)
target_link_libraries(test_state_validation PRIVATE einstein_core einstein_warnings)
einstein_add_test(state_validation test_state_validation TIMEOUT 30 LABEL core)

add_executable(test_game_state_guard game_state_guard_test.cpp)
target_link_libraries(test_game_state_guard PRIVATE einstein_core einstein_warnings)
einstein_add_test(game_state_guard test_game_state_guard TIMEOUT 30 LABEL core)

add_executable(test_game_seed game_seed_test.cpp)
target_link_libraries(test_game_seed PRIVATE einstein_core einstein_warnings)
einstein_add_test(game_seed test_game_seed TIMEOUT 30 LABEL core)

add_executable(test_ai_search ai_search_test.cpp)
target_link_libraries(test_ai_search PRIVATE einstein_ai einstein_warnings)
einstein_add_test(ai_search test_ai_search TIMEOUT 120 LABEL ai)

add_executable(test_fnv1a fnv1a_test.cpp)
target_include_directories(test_fnv1a PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(test_fnv1a PRIVATE einstein_warnings)
einstein_add_test(fnv1a test_fnv1a TIMEOUT 30 LABEL core)

add_executable(test_ai_level ai_level_test.cpp)
target_link_libraries(test_ai_level PRIVATE einstein_ai einstein_warnings)
einstein_add_test(ai_level test_ai_level TIMEOUT 30 LABEL ai)

# 一层基线策略：贪婪与防守只给对手池用，不进界面档位。
add_executable(test_ai_baseline ai_baseline_test.cpp)
target_link_libraries(test_ai_baseline PRIVATE einstein_ai einstein_warnings)
einstein_add_test(ai_baseline test_ai_baseline TIMEOUT 30 LABEL ai)

# 匹配执行器放在 benchmarks/ 下，测试直接复用，避免复制一份自对弈循环。
add_executable(test_ai_match ai_match_test.cpp)
target_include_directories(test_ai_match PRIVATE ${PROJECT_SOURCE_DIR}/benchmarks)
target_link_libraries(test_ai_match PRIVATE einstein_ai einstein_core einstein_warnings)
einstein_add_test(ai_match test_ai_match TIMEOUT 30 LABEL ai)

# 训练器不在运行时库里，用一个脚本用例验证 --depth 不是死参数；两局一 epoch
# 足够产生不同的自对弈轨迹，又不会把测试时间拖长。
set(NTUPLE_TRAIN_DEPTH_DIR ${CMAKE_CURRENT_BINARY_DIR}/ntuple_train_depth)
file(MAKE_DIRECTORY ${NTUPLE_TRAIN_DEPTH_DIR})
add_test(NAME ntuple_train_depth
         COMMAND ${CMAKE_COMMAND}
                 "-DTRAINER=$<TARGET_FILE:einstein_train_ntuple>"
                 "-DOUTPUT_DIR=${NTUPLE_TRAIN_DEPTH_DIR}"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/ntuple_train_depth_test.cmake)
set_tests_properties(ntuple_train_depth PROPERTIES TIMEOUT 90 LABELS ai)

# 训练器参数入口：--help 成功、无参数/非法参数失败，且非法浮点不能写出坏模型。
set(NTUPLE_TRAIN_VALIDATION_DIR ${CMAKE_CURRENT_BINARY_DIR}/ntuple_train_validation)
file(MAKE_DIRECTORY ${NTUPLE_TRAIN_VALIDATION_DIR})
add_test(NAME ntuple_train_validation
         COMMAND ${CMAKE_COMMAND}
                 "-DTRAINER=$<TARGET_FILE:einstein_train_ntuple>"
                 "-DOUTPUT_DIR=${NTUPLE_TRAIN_VALIDATION_DIR}"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/ntuple_train_validation_test.cmake)
set_tests_properties(ntuple_train_validation PROPERTIES TIMEOUT 30 LABELS ai)

add_executable(test_botzone_protocol botzone_protocol_test.cpp)
# 协议库已 PUBLIC 暴露 core/ai 与 third_party 的 include，测试只需链接它。
target_link_libraries(test_botzone_protocol PRIVATE einstein_botzone_protocol einstein_warnings)
einstein_add_test(botzone_protocol test_botzone_protocol TIMEOUT 60 LABEL botzone)

add_executable(test_save_level save_level_test.cpp)
# 测试要直接改 SQLite 里的 data 列来伪造缺档位的数据，因此显式链接 sqlite3；
# storage 自身只 PRIVATE 依赖它，不会自动传递过来。
target_link_libraries(test_save_level PRIVATE einstein_storage sqlite3 einstein_warnings)
# 每个用例独占一个工作目录：存档文件名由测试自己决定，不同时跑也不会互删。
set(SAVE_LEVEL_WORK_DIR ${CMAKE_CURRENT_BINARY_DIR}/save_level)
file(MAKE_DIRECTORY ${SAVE_LEVEL_WORK_DIR})
einstein_add_test(save_level test_save_level
                  TIMEOUT 60 LABEL storage
                  WORKING_DIRECTORY ${SAVE_LEVEL_WORK_DIR})

add_executable(test_storage_roundtrip storage_roundtrip_test.cpp)
# 与 save_level 一样：伪造损坏数据要直接写 SQLite，因此显式链接 sqlite3。
target_link_libraries(test_storage_roundtrip PRIVATE einstein_storage sqlite3 einstein_warnings)
set(STORAGE_ROUNDTRIP_WORK_DIR ${CMAKE_CURRENT_BINARY_DIR}/storage_roundtrip)
file(MAKE_DIRECTORY ${STORAGE_ROUNDTRIP_WORK_DIR})
einstein_add_test(storage_roundtrip test_storage_roundtrip
                  TIMEOUT 60 LABEL storage
                  WORKING_DIRECTORY ${STORAGE_ROUNDTRIP_WORK_DIR})

# 参数绑定失败要用越界下标触发，测试直接覆盖 storage 的 SQLite 封装。
add_executable(test_storage_bind storage_bind_test.cpp)
target_link_libraries(test_storage_bind PRIVATE einstein_storage sqlite3 einstein_warnings)
set(STORAGE_BIND_WORK_DIR ${CMAKE_CURRENT_BINARY_DIR}/storage_bind)
file(MAKE_DIRECTORY ${STORAGE_BIND_WORK_DIR})
einstein_add_test(storage_bind test_storage_bind
                  TIMEOUT 30 LABEL storage
                  WORKING_DIRECTORY ${STORAGE_BIND_WORK_DIR})

if(EINSTEIN_BUILD_GUI)
    add_executable(test_gui_reconcile gui_reconcile_test.cpp)
    target_link_libraries(test_gui_reconcile PRIVATE einstein_gui_lib einstein_warnings)
    einstein_add_test(gui_reconcile test_gui_reconcile
                      TIMEOUT 60 LABEL gui
                      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                      RESOURCE_LOCK qt_gui)

    # 状态栏与掷骰按钮的可操作性：无骰子时的文案兜底，以及掷骰失败后的按钮恢复。
    add_executable(test_gui_status gui_status_test.cpp)
    target_link_libraries(test_gui_status PRIVATE einstein_gui_lib einstein_warnings)
    einstein_add_test(gui_status test_gui_status
                      TIMEOUT 60 LABEL gui
                      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                      RESOURCE_LOCK qt_gui)

    add_executable(test_gui_game_widget gui_game_widget_test.cpp)
    target_link_libraries(test_gui_game_widget PRIVATE einstein_gui_lib einstein_warnings)
    einstein_add_test(gui_game_widget test_gui_game_widget
                      TIMEOUT 60 LABEL gui
                      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                      RESOURCE_LOCK qt_gui)

    # 开局异常边界不依赖对话框事件循环；注入抛异常的动作即可回归。
    add_executable(test_gui_start_guard gui_start_guard_test.cpp)
    target_link_libraries(test_gui_start_guard PRIVATE einstein_gui_lib einstein_warnings)
    einstein_add_test(gui_start_guard test_gui_start_guard
                      TIMEOUT 30 LABEL gui
                      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                      RESOURCE_LOCK qt_gui)

    add_executable(test_toast_fade toast_fade_test.cpp)
    target_link_libraries(test_toast_fade PRIVATE einstein_gui_lib einstein_warnings)
    einstein_add_test(toast_fade test_toast_fade
                      TIMEOUT 60 LABEL gui
                      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                      RESOURCE_LOCK qt_gui)

    # 骰子绘制：非法点数必须画出错误标记，不能留下白色空骰面。
    add_executable(test_dice_widget dice_widget_test.cpp)
    target_link_libraries(test_dice_widget PRIVATE einstein_gui_lib einstein_warnings)
    einstein_add_test(dice_widget test_dice_widget
                      TIMEOUT 60 LABEL gui
                      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                      RESOURCE_LOCK qt_gui)

    # 对话框用例：直接构造并操作控件，不进入模态循环。
    # 存档对话框按相对路径打开 einstein_save.db，因此必须有独立工作目录；
    # 显式链接 sqlite3，原因与 save_level 相同（storage 只 PRIVATE 依赖它）。
    add_executable(test_gui_dialogs gui_dialogs_test.cpp)
    target_link_libraries(test_gui_dialogs PRIVATE einstein_gui_lib sqlite3 einstein_warnings)
    set(GUI_DIALOGS_WORK_DIR ${CMAKE_CURRENT_BINARY_DIR}/gui_dialogs)
    file(MAKE_DIRECTORY ${GUI_DIALOGS_WORK_DIR})
    einstein_add_test(gui_dialogs test_gui_dialogs
                      TIMEOUT 60 LABEL gui
                      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                      RESOURCE_LOCK qt_gui
                      WORKING_DIRECTORY ${GUI_DIALOGS_WORK_DIR})

    # 样式表回归：QSS 编进测试可执行文件，加载后展开下拉列表，
    # 断言没有 QFont 字号警告（px 字号会让弹出层拿到 pointSize 为 -1 的字体）。
    add_executable(test_gui_style gui_style_test.cpp ${PROJECT_SOURCE_DIR}/src/ui/gui/resources.qrc)
    set_target_properties(test_gui_style PROPERTIES AUTORCC ON)
    target_link_libraries(test_gui_style PRIVATE einstein_gui_lib einstein_warnings)
    einstein_add_test(gui_style test_gui_style
                      TIMEOUT 60 LABEL gui
                      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                      RESOURCE_LOCK qt_gui)
endif()

# CLI 用例统一在独立目录里跑：CLI 的默认存档库是相对路径 einstein_save.db，
# 固定工作目录可以避免读到开发者本机遗留的存档，也能防止用例间互相影响。
set(CLI_WORK_DIR ${CMAKE_CURRENT_BINARY_DIR}/cli)
file(MAKE_DIRECTORY ${CLI_WORK_DIR})

# CLI 生命周期回归：EOF 必须干净退出，菜单输入 3 必须正常退出。
# 两个场景共用一个脚本，避免为同一段启动流程维护两份进程调用。
add_test(NAME cli_lifecycle
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:einstein_cli>
                 -DEOF_INPUT=${CMAKE_CURRENT_SOURCE_DIR}/data/eof_input.txt
                 -DEXIT_INPUT=${CMAKE_CURRENT_SOURCE_DIR}/data/cli_exit_input.txt
                 -DDB=${CLI_WORK_DIR}/cli_lifecycle.db
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_lifecycle_test.cmake
)
set_tests_properties(cli_lifecycle PROPERTIES
                     TIMEOUT 30 LABELS cli WORKING_DIRECTORY ${CLI_WORK_DIR})

# 交互会话用例：从主菜单一路走到开局，覆盖错误输入重试与中途 EOF。
# 使用独立工作目录，避免与其它 CLI 用例共享 einstein_save.db 而产生跨用例干扰。
set(CLI_SESSION_WORK_DIR ${CMAKE_CURRENT_BINARY_DIR}/cli_session)
file(MAKE_DIRECTORY ${CLI_SESSION_WORK_DIR})
add_test(NAME cli_session
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:einstein_cli>
                 -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/data/cli_session_input.txt
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_session_test.cmake
)
set_tests_properties(cli_session PROPERTIES
                     TIMEOUT 30 LABELS cli WORKING_DIRECTORY ${CLI_SESSION_WORK_DIR})

# 参数错误用例：未知参数、--db 缺值、--seed 缺值都在打开存档库之前返回退出码 2，
# 因此不需要输入文件，也不会留下数据库。
add_test(NAME cli_args
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:einstein_cli>
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_args_test.cmake
)
set_tests_properties(cli_args PROPERTIES
                     TIMEOUT 30 LABELS cli WORKING_DIRECTORY ${CLI_WORK_DIR})

# 存档往返回例：第一次运行 save + exit，第二次运行读档。
# 两次共用同一个 --db 文件，独立工作目录避免与其它 CLI 用例互相影响。
set(CLI_FLOW_WORK_DIR ${CMAKE_CURRENT_BINARY_DIR}/cli_flow)
file(MAKE_DIRECTORY ${CLI_FLOW_WORK_DIR})
add_test(NAME cli_flow
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:einstein_cli>
                 -DSAVE_INPUT=${CMAKE_CURRENT_SOURCE_DIR}/data/cli_flow_save.txt
                 -DLOAD_INPUT=${CMAKE_CURRENT_SOURCE_DIR}/data/cli_flow_load.txt
                 -DDB=${CLI_FLOW_WORK_DIR}/einstein_save.db
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_flow_test.cmake
)
set_tests_properties(cli_flow PROPERTIES
                     TIMEOUT 30 LABELS cli WORKING_DIRECTORY ${CLI_FLOW_WORK_DIR})

# CLI 异常边界：先生成一个 saves 表结构损坏的数据库，再让 CLI 选择“读档”。
# 辅助程序只负责造库，不注册为独立用例；它直接链接 sqlite3，避免 SaveManager
# 在构造时把表修好。
add_executable(make_broken_save_db make_broken_save_db.cpp)
target_link_libraries(make_broken_save_db PRIVATE sqlite3 einstein_warnings)
set(CLI_BROKEN_DB_WORK_DIR ${CMAKE_CURRENT_BINARY_DIR}/cli_broken_db)
file(MAKE_DIRECTORY ${CLI_BROKEN_DB_WORK_DIR})
add_test(NAME cli_broken_db
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:einstein_cli>
                 -DHELPER=$<TARGET_FILE:make_broken_save_db>
                 -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/data/cli_broken_db_input.txt
                 -DWORKDIR=${CLI_BROKEN_DB_WORK_DIR}
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_broken_db_test.cmake
)
set_tests_properties(cli_broken_db PROPERTIES
                     TIMEOUT 30 LABELS cli WORKING_DIRECTORY ${CLI_BROKEN_DB_WORK_DIR})

# CLI 终局展示：辅助程序写入一份「红方一步占角」的存档，CLI 读档后走那一步，
# 检查终局棋盘、获胜方与返回提示。辅助程序只造库，不注册为独立用例。
add_executable(make_endgame_save make_endgame_save.cpp)
target_link_libraries(make_endgame_save PRIVATE einstein_storage sqlite3 einstein_warnings)
set(CLI_ENDGAME_WORK_DIR ${CMAKE_CURRENT_BINARY_DIR}/cli_endgame)
file(MAKE_DIRECTORY ${CLI_ENDGAME_WORK_DIR})
add_test(NAME cli_endgame
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:einstein_cli>
                 -DHELPER=$<TARGET_FILE:make_endgame_save>
                 -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/data/cli_endgame_input.txt
                 -DDB=${CLI_ENDGAME_WORK_DIR}/einstein_save.db
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_endgame_test.cmake
)
set_tests_properties(cli_endgame PROPERTIES
                     TIMEOUT 30 LABELS cli WORKING_DIRECTORY ${CLI_ENDGAME_WORK_DIR})

# CLI 终局 + EOF：电脑一手结束对局后 stdin 立即结束，终局展示仍必须出现。
add_test(NAME cli_eof_after_ai
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:einstein_cli>
                 -DHELPER=$<TARGET_FILE:make_endgame_save>
                 -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/data/cli_eof_after_ai_input.txt
                 -DDB=${CLI_ENDGAME_WORK_DIR}/eof_after_ai.db
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_eof_after_ai_test.cmake
)
set_tests_properties(cli_eof_after_ai PROPERTIES
                     TIMEOUT 30 LABELS cli WORKING_DIRECTORY ${CLI_ENDGAME_WORK_DIR})

# 匹配工具用例：参数表校验、布阵来源、镜像自检、逐手耗时与 CSV 报告的往返。
# depth=2 的 4 局对局毫秒级完成，不需要大样本；独立工作目录避免留下 CSV。
set(MATCH_CLI_WORK_DIR ${CMAKE_CURRENT_BINARY_DIR}/match_cli)
file(MAKE_DIRECTORY ${MATCH_CLI_WORK_DIR})
add_test(NAME match_cli
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:einstein_match>
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/match_cli_test.cmake
)
set_tests_properties(match_cli PROPERTIES
                     TIMEOUT 60 LABELS cli WORKING_DIRECTORY ${MATCH_CLI_WORK_DIR})

# 纯解析单测：不启动进程、不依赖 Qt/SQLite，专门覆盖整行数字与菜单编号的边界。
add_executable(test_parse_integer parse_integer_test.cpp)
target_link_libraries(test_parse_integer PRIVATE einstein_parse)
einstein_add_test(parse_integer test_parse_integer TIMEOUT 30 LABEL cli)

add_executable(test_menu_input menu_input_test.cpp)
target_link_libraries(test_menu_input PRIVATE einstein_parse)
einstein_add_test(menu_input test_menu_input TIMEOUT 30 LABEL cli)

add_executable(test_parse_args parse_args_test.cpp)
target_link_libraries(test_parse_args PRIVATE einstein_parse)
einstein_add_test(parse_args test_parse_args TIMEOUT 30 LABEL cli)
