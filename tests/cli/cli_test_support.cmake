# 用真实输入启动 CLI。错误参数的退出码由 cli_args 单独验证。
include("${CMAKE_CURRENT_LIST_DIR}/../support/test_directory.cmake")

function(run_cli output input)
    execute_process(
        COMMAND "${EXE}" ${ARGN}
        WORKING_DIRECTORY "${work}"
        INPUT_FILE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/data/${input}"
        OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr RESULT_VARIABLE result
        TIMEOUT 20 ENCODING UTF-8
    )
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "${input} 运行失败 (${result})\n${stdout}\n${stderr}")
    endif()
    set(${output} "${stdout}" PARENT_SCOPE)
endfunction()

function(expect_output variable)
    foreach(text IN LISTS ARGN)
        string(FIND "${${variable}}" "${text}" pos)
        if(pos EQUAL -1)
            message(FATAL_ERROR "${variable} 缺少「${text}」\n${${variable}}")
        endif()
    endforeach()
endfunction()

# 造库程序和 CLI 在同一个空目录中工作，使用相对路径。
function(prepare_save filename)
    execute_process(
        COMMAND "${HELPER}" "${filename}" ${ARGN}
        WORKING_DIRECTORY "${work}"
        RESULT_VARIABLE result ERROR_VARIABLE stderr
        TIMEOUT 20 ENCODING UTF-8
    )
    if(NOT result STREQUAL "0" OR NOT EXISTS "${work}/${filename}")
        message(FATAL_ERROR "生成测试存档失败 (${result})\n${stderr}")
    endif()
endfunction()
