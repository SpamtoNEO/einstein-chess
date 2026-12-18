# 非法菜单、档位、颜色和布阵应允许重试。最后一个输入是人类走子，电脑走完后遇到 EOF。
include("${CMAKE_CURRENT_LIST_DIR}/cli_test_support.cmake")

run_cli(session cli_session_input.txt --seed 42)
expect_output(session "命令不合法" "没有找到任何存档" "电脑对手: 常规对弈" "期望搜索" "只看一步"
              "你选择了红方" "布阵失败:" "【开始游戏】" "本局随机种子: 42"
              "你掷出了: 3" "输入已结束，本局结束。" "输入已结束，退出。")

# 选项输错后仍能重试，布阵的两个长度错误和一个重复编号也都能重试。
function(expect_retries prompt attempts)
    string(REGEX MATCHALL "${prompt}" matches "${session}")
    list(LENGTH matches count)
    if(count LESS attempts)
        message(FATAL_ERROR "未按预期重试 ${prompt}\n${session}")
    endif()
endfunction()
expect_retries("请选择电脑对手" 2)
expect_retries("请选择你方颜色" 2)
expect_retries("请输入 红方" 4)
expect_retries("轮到你了，按回车掷骰子" 2)
expect_output(session "未掷骰")

# 骰序固定，电脑可以选择任意合法落点。走完之后必须停在继续提示。
if(NOT session MATCHES "电脑掷出了: [1-6]，从 [^\n]+走到了 [^\n]+\n按回车继续")
    message(FATAL_ERROR "电脑没有完成回合并等待继续\n${session}")
endif()

clean_test_directory()
