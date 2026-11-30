# CLI 生命周期回归：启动后 EOF 必须干净退出，主菜单输入 3 必须正常退出。
#
# 用法：cmake -DEXE=<einstein_cli> -DEOF_INPUT=<eof 输入文件>
#            -DEXIT_INPUT=<退出输入文件> [-DDB=<存档库路径>]
#            -P cli_lifecycle_test.cmake
#
# 合并原 cli_eof 与 cli_exit 两个用例：两者共用“启动 → 读 stdin → 退出”
# 的流程，分开跑只会多一次进程启动；合并后仍保留两条语义断言，避免
# 只数输出字节而漏掉“安静地不退出”或“走错分支”。

if(NOT DEFINED EXE OR NOT DEFINED EOF_INPUT OR NOT DEFINED EXIT_INPUT)
    message(FATAL_ERROR
        "cli_lifecycle_test.cmake requires -DEXE, -DEOF_INPUT and -DEXIT_INPUT")
endif()

# 场景一：stdin 立即结束。必须打印 EOF 提示，且主菜单提示只出现一次。
execute_process(
    COMMAND "${EXE}"
    INPUT_FILE "${EOF_INPUT}"
    OUTPUT_VARIABLE eof_stdout
    ERROR_VARIABLE eof_stderr
    RESULT_VARIABLE eof_result
    TIMEOUT 20
    ENCODING UTF-8
)

if(NOT eof_result STREQUAL "0")
    message(FATAL_ERROR
        "CLI did not exit cleanly on EOF (result='${eof_result}').\n"
        "stdout:\n${eof_stdout}\nstderr:\n${eof_stderr}")
endif()

string(LENGTH "${eof_stdout}" eof_length)
if(eof_length GREATER 4096)
    message(FATAL_ERROR
        "CLI produced ${eof_length} bytes on EOF; 这看起来是提示循环。")
endif()

string(FIND "${eof_stdout}" "输入已结束，退出。" eof_notice)
if(eof_notice EQUAL -1)
    message(FATAL_ERROR
        "CLI exited without printing the EOF notice.\nstdout:\n${eof_stdout}")
endif()

string(REGEX MATCHALL "请选择" menu_prompts "${eof_stdout}")
list(LENGTH menu_prompts prompt_count)
if(prompt_count GREATER 1)
    message(FATAL_ERROR
        "CLI printed the main-menu prompt ${prompt_count} times on EOF; "
        "stdout looks like a prompt loop.")
endif()

# 场景二：用户主动选择 3。必须打印感谢语，且不能落到 EOF 分支。
if(DEFINED DB AND NOT DB STREQUAL "")
    set(DB_ARGS --db "${DB}")
else()
    set(DB_ARGS)
endif()

execute_process(
    COMMAND "${EXE}" ${DB_ARGS}
    INPUT_FILE "${EXIT_INPUT}"
    OUTPUT_VARIABLE exit_stdout
    ERROR_VARIABLE exit_stderr
    RESULT_VARIABLE exit_result
    TIMEOUT 20
    ENCODING UTF-8
)

if(NOT exit_result STREQUAL "0")
    message(FATAL_ERROR
        "CLI did not exit with 0 after choosing '3' (result='${exit_result}').\n"
        "stdout:\n${exit_stdout}\nstderr:\n${exit_stderr}")
endif()

string(FIND "${exit_stdout}" "感谢你的游玩" farewell)
if(farewell EQUAL -1)
    message(FATAL_ERROR
        "CLI did not print the farewell message after choosing '3'.\n"
        "stdout:\n${exit_stdout}")
endif()

string(FIND "${exit_stdout}" "输入已结束" exit_eof_notice)
if(NOT exit_eof_notice EQUAL -1)
    message(FATAL_ERROR
        "CLI took the EOF path instead of the normal exit path.\nstdout:\n${exit_stdout}")
endif()

string(LENGTH "${exit_stdout}" exit_length)
if(exit_length GREATER 4096)
    message(FATAL_ERROR
        "CLI produced ${exit_length} bytes for a single exit; expected a short menu.")
endif()

if(DEFINED DB AND NOT DB STREQUAL "")
    string(FIND "${exit_stdout}" "存档会保存在" db_notice)
    if(db_notice EQUAL -1)
        message(FATAL_ERROR
            "CLI did not print the resolved save database path.\nstdout:\n${exit_stdout}")
    endif()
    if(NOT EXISTS "${DB}")
        message(FATAL_ERROR "CLI did not create the database requested by --db: ${DB}")
    endif()
    file(REMOVE "${DB}")
endif()

message(STATUS
    "cli_lifecycle: EOF ${eof_length} bytes, exit ${exit_length} bytes, both clean")
