# CLI 存档往返回归：第一次运行在对局内 save 后 exit 回菜单并退出；
# 第二次运行从菜单读档，检查列表、档位、棋盘与随机种子都恢复。
#
# 用法：cmake -DEXE=<einstein_cli> -DSAVE_INPUT=<...> -DLOAD_INPUT=<...>
#            -DDB=<存档库路径> -P cli_flow_test.cmake
#
# 两次运行共用同一个 --db 文件，验证存档真的落在指定位置，而不是默认工作目录。

foreach(required EXE SAVE_INPUT LOAD_INPUT DB)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "cli_flow_test.cmake requires -D${required}=<path>")
    endif()
endforeach()

# 第一次：开局、掷骰后输入 save 写入名为 flow 的存档，再输入 exit 回菜单退出。
execute_process(
    COMMAND "${EXE}" --db "${DB}"
    INPUT_FILE "${SAVE_INPUT}"
    OUTPUT_VARIABLE save_stdout
    ERROR_VARIABLE save_stderr
    RESULT_VARIABLE save_result
    TIMEOUT 20
    ENCODING UTF-8
)

if(NOT save_result STREQUAL "0")
    message(FATAL_ERROR
        "First run did not exit with 0 (result='${save_result}').\n"
        "stdout:\n${save_stdout}\nstderr:\n${save_stderr}")
endif()

string(FIND "${save_stdout}" "存档成功" saved)
if(saved EQUAL -1)
    message(FATAL_ERROR "First run did not report a successful save.\nstdout:\n${save_stdout}")
endif()

string(FIND "${save_stdout}" "本局随机种子:" seed_notice)
if(seed_notice EQUAL -1)
    message(FATAL_ERROR "First run did not print the game seed.\nstdout:\n${save_stdout}")
endif()

if(NOT EXISTS "${DB}")
    message(FATAL_ERROR "First run did not create the database: ${DB}")
endif()

# 第二次：菜单选读档，从列表里选第 1 条，读档后停在人类回合等输入；
# 输入到 EOF，棋盘与种子提示都应已经打印。
execute_process(
    COMMAND "${EXE}" --db "${DB}"
    INPUT_FILE "${LOAD_INPUT}"
    OUTPUT_VARIABLE load_stdout
    ERROR_VARIABLE load_stderr
    RESULT_VARIABLE load_result
    TIMEOUT 20
    ENCODING UTF-8
)

if(NOT load_result STREQUAL "0")
    message(FATAL_ERROR
        "Second run did not exit with 0 (result='${load_result}').\n"
        "stdout:\n${load_stdout}\nstderr:\n${load_stderr}")
endif()

foreach(expected "【可用存档】" "flow" "已开始游戏 (电脑强度:" "本局随机种子:" "【当前棋盘】" "R1")
    string(FIND "${load_stdout}" "${expected}" hit)
    if(hit EQUAL -1)
        message(FATAL_ERROR
            "Second run did not print '${expected}'.\nstdout:\n${load_stdout}")
    endif()
endforeach()

string(FIND "${load_stdout}" "没有找到任何存档" empty_list)
if(NOT empty_list EQUAL -1)
    message(FATAL_ERROR "Second run reported an empty save list.\nstdout:\n${load_stdout}")
endif()

file(REMOVE "${DB}")

message(STATUS "cli_flow: saved a game, listed it and reloaded the board")
