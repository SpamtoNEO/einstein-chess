# 直接运行参赛程序，检查标准输入输出的边界。棋盘解析细节由 botzone_protocol 覆盖。
include("${CMAKE_CURRENT_LIST_DIR}/test_directory.cmake")

function(run_bot case_name)
    execute_process(
        COMMAND "${EXE}"
        INPUT_FILE "${work}/input.txt"
        WORKING_DIRECTORY "${work}"
        OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr RESULT_VARIABLE result
        TIMEOUT 10 ENCODING UTF-8
    )
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "${case_name} 退出异常 (${result})\n${stderr}")
    endif()
    if(case_name STREQUAL "eof")
        if(NOT stdout STREQUAL "" OR NOT stderr STREQUAL "")
            message(FATAL_ERROR "没有输入时应安静退出")
        endif()
        return()
    endif()

    # 标准输出只能有一行 JSON，诊断信息只能进入标准错误。
    if(NOT stdout MATCHES "^[{][^\r\n]*[}]\n$")
        message(FATAL_ERROR "${case_name} 响应不止一帧或格式错误\n${stdout}")
    endif()
    string(JSON kind TYPE "${stdout}" response)
    if(NOT kind STREQUAL "OBJECT")
        message(FATAL_ERROR "${case_name} 缺少 response 对象")
    endif()
    if(case_name STREQUAL "move")
        if(NOT stderr STREQUAL "")
            message(FATAL_ERROR "合法请求产生了错误信息\n${stderr}")
        endif()
        string(JSON response GET "${stdout}" response)
        string(JSON won EQUAL "${response}" [[{"x0":3,"y0":4,"x1":4,"y1":4}]])
        if(NOT won)
            message(FATAL_ERROR "未返回唯一合法走法\n${stdout}")
        endif()
    else()
        string(JSON fields LENGTH "${stdout}" response)
        if(NOT fields EQUAL 0 OR NOT stderr MATCHES "协议错误")
            message(FATAL_ERROR "${case_name} 应报告错误并返回空响应\n${stdout}\n${stderr}")
        endif()
    endif()
endfunction()

file(WRITE "${work}/input.txt" "")
run_bot(eof)

# 红 1 在右边界，只能下移占角。第二行不是本次调用的输入。
file(WRITE "${work}/input.txt" [=[{"requests":[{"phase":"move","color":0,"dice":1,"board":[[0,0,0,0,0],[0,0,0,0,0],[0,0,0,0,0],[0,0,0,0,1],[-1,0,0,0,0]]}]}]=] "\n{}\n")
run_bot(move)

file(WRITE "${work}/input.txt" "{\n")
run_bot(malformed)

# 本身是合法 JSON，末尾空格使整帧超长，避免误把解析失败当成长度保护通过。
string(REPEAT " " 1048576 padding)
file(WRITE "${work}/input.txt" "{}${padding}\n")
run_bot(oversize)

clean_test_directory()
