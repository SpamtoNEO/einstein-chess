# CLI 终局展示回归：先造一份「红方一步占角」的存档，再让 CLI 读档走那一步，
# 检查终局棋盘、获胜方与返回主菜单的提示都出现，且退出码为 0。
#
# 用法：cmake -DEXE=<einstein_cli> -DHELPER=<make_endgame_save>
#            -DINPUT=<...> -DDB=<存档库路径> -P cli_endgame_test.cmake

foreach(required EXE HELPER INPUT DB)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "cli_endgame_test.cmake requires -D${required}=<path>")
    endif()
endforeach()

# 造库：辅助程序直接调用 SaveManager，局面经过状态校验后才落盘。
execute_process(
    COMMAND "${HELPER}" "${DB}"
    OUTPUT_VARIABLE helper_stdout
    ERROR_VARIABLE helper_stderr
    RESULT_VARIABLE helper_result
    TIMEOUT 20
    ENCODING UTF-8
)

if(NOT helper_result STREQUAL "0")
    message(FATAL_ERROR
        "Helper did not create the endgame save (result='${helper_result}').\n"
        "stdout:\n${helper_stdout}\nstderr:\n${helper_stderr}")
endif()

if(NOT EXISTS "${DB}")
    message(FATAL_ERROR "Helper did not create the database: ${DB}")
endif()

# 读档后人类回合已带骰子，直接输入 3 4 4 4；这一步让红方占角。
execute_process(
    COMMAND "${EXE}" --db "${DB}"
    INPUT_FILE "${INPUT}"
    OUTPUT_VARIABLE cli_stdout
    ERROR_VARIABLE cli_stderr
    RESULT_VARIABLE cli_result
    TIMEOUT 20
    ENCODING UTF-8
)

if(NOT cli_result STREQUAL "0")
    message(FATAL_ERROR
        "CLI did not exit with 0 after the winning move (result='${cli_result}').\n"
        "stdout:\n${cli_stdout}\nstderr:\n${cli_stderr}")
endif()

foreach(expected "【游戏已结束】" "红方 获胜" "按回车返回主菜单")
    string(FIND "${cli_stdout}" "${expected}" hit)
    if(hit EQUAL -1)
        message(FATAL_ERROR
            "CLI did not print '${expected}' after the winning move.\n"
            "stdout:\n${cli_stdout}")
    endif()
endforeach()

file(REMOVE "${DB}")

message(STATUS "cli_endgame: loaded a one-move win and printed the result")
