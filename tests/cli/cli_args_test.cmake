# 错误参数在进入菜单和打开存档之前就应返回 2。
include("${CMAKE_CURRENT_LIST_DIR}/../support/test_directory.cmake")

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
expect_bad_args("需要一个存档文件路径" --db)
expect_bad_args("--seed 需要一个" --seed)
foreach(seed IN ITEMS -1 +1 4294967296 not-a-number)
    expect_bad_args("--seed 需要一个" --seed "${seed}")
endforeach()

clean_test_directory()
