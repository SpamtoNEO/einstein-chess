# CLI 终局 + EOF 回归：电脑一手终结对局后 stdin 立即结束，终局展示不能被跳过。
#
# 用法：cmake -DEXE=<einstein_cli> -DHELPER=<make_endgame_save>
#            -DINPUT=<空输入文件> -DDB=<存档库路径>
#            -P cli_eof_after_ai_test.cmake
#
# 历史缺陷 `#cli-eof-after-ai`：AI 落子形成终局后仍无条件等回车，EOF 时直接
# return，绕过循环外的终局展示。这里用「红方只有 1 号在 (4,3)」的存档，任意
# 骰点都只能向右占角，保证 AI 一手结束对局。

foreach(required EXE HELPER INPUT DB)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "cli_eof_after_ai_test.cmake requires -D${required}=<path>")
    endif()
endforeach()

execute_process(
    COMMAND "${HELPER}" "${DB}" ai-win
    OUTPUT_VARIABLE helper_stdout
    ERROR_VARIABLE helper_stderr
    RESULT_VARIABLE helper_result
    TIMEOUT 20
    ENCODING UTF-8
)

if(NOT helper_result STREQUAL "0")
    message(FATAL_ERROR
        "Helper did not create the AI-win save (result='${helper_result}').\n"
        "stdout:\n${helper_stdout}\nstderr:\n${helper_stderr}")
endif()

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
        "CLI did not exit with 0 after the AI-winning move (result='${cli_result}').\n"
        "stdout:\n${cli_stdout}\nstderr:\n${cli_stderr}")
endif()

foreach(expected "电脑掷出了" "【游戏已结束】" "红方 获胜" "按回车返回主菜单")
    string(FIND "${cli_stdout}" "${expected}" hit)
    if(hit EQUAL -1)
        message(FATAL_ERROR
            "CLI did not print '${expected}' after the AI-winning move.\n"
            "stdout:\n${cli_stdout}")
    endif()
endforeach()

file(REMOVE "${DB}")

message(STATUS "cli_eof_after_ai: AI ended the game, EOF did not skip the result")
