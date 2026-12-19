# 查看帮助和参数出错都不应进入菜单或打开存档库。
include("${CMAKE_CURRENT_LIST_DIR}/cli_test_support.cmake")

run_cli(short_help eof_input.txt -h)
run_cli(help_first eof_input.txt --help --unknown)
run_cli(long_help eof_input.txt --db help.db --seed 42 --help)
expect_output(short_help "--help" "--seed" "--db" "起点行" "save" "exit")
if(NOT short_help STREQUAL long_help OR NOT short_help STREQUAL help_first OR short_help MATCHES "请选择|输入已结束"
   OR EXISTS "${work}/einstein_save.db" OR EXISTS "${work}/help.db")
    message(FATAL_ERROR "两种帮助应直接输出同一份说明并退出\n${short_help}\n${long_help}")
endif()

function(expect_bad_args reason)
    execute_process(
        COMMAND "${EXE}" ${ARGN}
        WORKING_DIRECTORY "${work}"
        INPUT_FILE "${CMAKE_CURRENT_LIST_DIR}/data/eof_input.txt"
        OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr RESULT_VARIABLE result
        TIMEOUT 20 ENCODING UTF-8
    )
    string(FIND "${stderr}" "${reason}" pos)
    if(NOT result STREQUAL "2" OR pos EQUAL -1 OR stdout MATCHES "请选择"
       OR EXISTS "${work}/einstein_save.db")
        message(FATAL_ERROR "未正确拒绝 ${ARGN} (${result})\n${stdout}\n${stderr}")
    endif()
endfunction()

expect_bad_args("未知参数" --bogus)
expect_bad_args("--help 不接受参数值" --help=1)
expect_bad_args("需要一个存档文件路径" --db)
expect_bad_args("需要一个存档文件路径" --db -h)
expect_bad_args("需要一个存档文件路径" --db --)
expect_bad_args(":memory:" --db :memory:)
expect_bad_args(":memory:" --db=:memory:)
if(EXISTS "${work}/-h" OR EXISTS "${work}/--")
    message(FATAL_ERROR "参数缺值时误建了存档库")
endif()
expect_bad_args("--seed 需要一个" --seed)
foreach(seed IN ITEMS -1 +1 4294967296 not-a-number)
    expect_bad_args("--seed 需要一个" --seed "${seed}")
endforeach()

execute_process(
    COMMAND "${EXE}" --db "${work}"
    WORKING_DIRECTORY "${work}"
    INPUT_FILE "${CMAKE_CURRENT_LIST_DIR}/data/eof_input.txt"
    OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr RESULT_VARIABLE result
    TIMEOUT 20 ENCODING UTF-8
)
if(NOT result STREQUAL "1" OR NOT stderr MATCHES "存档" OR stdout MATCHES "请选择")
    message(FATAL_ERROR "目录不能当作存档文件，打开失败时应以 1 退出\n${stdout}\n${stderr}")
endif()

# 路径中包含系统代码页未必能表示的字符，SQLite 应收到原文件名。
set(database "测试 对局 ♞.db")
execute_process(
    COMMAND "${EXE}" --db "${database}"
    WORKING_DIRECTORY "${work}"
    INPUT_FILE "${CMAKE_CURRENT_LIST_DIR}/data/eof_input.txt"
    OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr RESULT_VARIABLE result
    TIMEOUT 20 ENCODING UTF-8)
if(NOT result STREQUAL "0" OR NOT EXISTS "${work}/${database}")
    message(FATAL_ERROR "无法用原名创建存档库 (${result})\n${stdout}\n${stderr}")
endif()

clean_test_directory()
