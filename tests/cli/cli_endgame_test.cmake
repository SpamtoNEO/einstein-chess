# 人类或电脑占角获胜后，即使输入立即结束也必须展示终局。
include("${CMAKE_CURRENT_LIST_DIR}/cli_test_support.cmake")

if(AI_WIN)
    prepare_save(endgame.db ai-win)
    run_cli(output cli_eof_after_ai_input.txt --db endgame.db)
    expect_output(output "电脑掷出了")
else()
    prepare_save(endgame.db)
    run_cli(output cli_endgame_input.txt --db endgame.db)
endif()
expect_output(output "【游戏已结束】" "红方 获胜" "按回车返回主菜单")

clean_test_directory()
