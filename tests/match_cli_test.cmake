# 匹配工具用例：参数表、布阵来源、逐手耗时与 CSV 报告各覆盖一段可观察的行为。
#
# 用法：cmake -DEXE=<einstein_match> -P match_cli_test.cmake
#
# 用例只跑 depth=2 的 4 局对局，毫秒级完成；断言全部比对 ASCII 子串或固定文案，
# 不依赖终端编码，也不依赖具体棋谱（布阵对换后双方镜像等价，因此只需检查结构）。

if(NOT DEFINED EXE)
    message(FATAL_ERROR "match_cli_test.cmake requires -DEXE=<path>")
endif()

# 公共断言：把一次调用的输出落到父作用域，供各分支检查。
# 参数：case_name、期望退出码，其余参数原样传给 einstein_match。
function(run_match_tool case_name expected_code)
    execute_process(
        COMMAND "${EXE}" ${ARGN}
        OUTPUT_VARIABLE match_stdout
        ERROR_VARIABLE match_stderr
        RESULT_VARIABLE match_result
        TIMEOUT 30
        ENCODING UTF-8
    )
    if(NOT match_result STREQUAL "${expected_code}")
        message(FATAL_ERROR
            "[${case_name}] expected exit code ${expected_code}, got '${match_result}'.\n"
            "stdout:\n${match_stdout}\nstderr:\n${match_stderr}")
    endif()
    set(MATCH_STDOUT "${match_stdout}" PARENT_SCOPE)
    set(MATCH_STDERR "${match_stderr}" PARENT_SCOPE)
endfunction()

# 断言某段文本包含关键字；只比对关键字，允许文案微调。
function(expect_contains case_name haystack needle)
    string(FIND "${haystack}" "${needle}" hit)
    if(hit EQUAL -1)
        message(FATAL_ERROR "[${case_name}] output does not mention '${needle}'.\n${haystack}")
    endif()
endfunction()

# 1) 帮助必须列出参数表、布阵来源与报告模式三个新能力。
run_match_tool(help 0 --help)
expect_contains(help "${MATCH_STDOUT}" "--param-a")
expect_contains(help "${MATCH_STDOUT}" "--layouts-a")
expect_contains(help "${MATCH_STDOUT}" "--report")

# 2) 参数越界必须退出码 2，并在 stderr 里点出参数名与允许范围。
run_match_tool(bad-param 2 --param-a depth=0 --param-b depth=2 --games 2)
expect_contains(bad-param "${MATCH_STDERR}" "depth")
expect_contains(bad-param "${MATCH_STDERR}" "超出范围")

# 3) 同一布阵自对弈是镜像等价：汇总必须 100% 对称、无异常，并打印逐手耗时与 CSV。
run_match_tool(mirror 0
    --param-a depth=2 --param-b depth=2
    --layouts-a builtin:1 --layouts-b builtin:1
    --games 4 --seed 7 --csv match_cli_self.csv)
expect_contains(mirror "${MATCH_STDOUT}" "# spec:")
expect_contains(mirror "${MATCH_STDOUT}" "异常=0")
expect_contains(mirror "${MATCH_STDOUT}" "每手耗时 ms: n=")
expect_contains(mirror "${MATCH_STDOUT}" "A 胜率=50.00%")

# CSV 是唯一记录：spec 行、双方 layout id 与每手耗时列都必须写出来，
# 否则 --report 无法在不重跑对局的情况下重算分位数。
file(READ "${CMAKE_CURRENT_BINARY_DIR}/match_cli_self.csv" match_csv)
expect_contains(csv-spec "${match_csv}" "# spec:")
expect_contains(csv-layout-a "${match_csv}" "layout_a_id")
expect_contains(csv-layout-b "${match_csv}" "layout_b_id")
expect_contains(csv-moves "${match_csv}" "ms_moves")

# 4) 报告模式只读 CSV：合并同一份文件两次，局数与手数必须翻倍且仍然无异常。
run_match_tool(report 0 --report match_cli_self.csv match_cli_self.csv)
expect_contains(report "${MATCH_STDOUT}" "报告模式")
expect_contains(report "${MATCH_STDOUT}" "对局=8")
expect_contains(report "${MATCH_STDOUT}" "异常=0")

# 5) 布阵文件里的非法行必须在开赛前被拦住，而不是跑出脏结果。
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/match_cli_bad_layouts.txt" "1-2-3-4-5\n")
run_match_tool(bad-layout-file 2
    --param-a depth=2 --param-b depth=2
    --layouts-a file:match_cli_bad_layouts.txt --games 2)
expect_contains(bad-layout-file "${MATCH_STDERR}" "布阵文件第 1 行无效")

# 6) 规模上限：手误写成天文数字时必须在开赛前报错，而不是干跑一整夜。
run_match_tool(bad-games 2 --games 1000002 --param-a depth=2 --param-b depth=2)
expect_contains(bad-games "${MATCH_STDERR}" "--games")
expect_contains(bad-games "${MATCH_STDERR}" "不能超过")
run_match_tool(bad-max-plies 2 --max-plies 20000 --param-a depth=2 --param-b depth=2)
expect_contains(bad-max-plies "${MATCH_STDERR}" "--max-plies")

# 7) 权重只有 n-tuple 评估才用得上：给了权重却不是 n-tuple 时必须报错，不能静默忽略。
run_match_tool(bad-weights 2 --weights-a nope.bin --param-a depth=2 --param-b depth=2 --games 2)
expect_contains(bad-weights "${MATCH_STDERR}" "权重")

# 8) 墙钟预算键只给 Botzone 这类无人值守调用用：负值必须在开赛前被拦住，
#    正数则被接受并写进 spec 行，便于事后确认这一局是不是被墙钟截断的。
run_match_tool(bad-time-budget 2 --param-a time_budget_ms=-1 --games 2)
expect_contains(bad-time-budget "${MATCH_STDERR}" "超出范围")
run_match_tool(time-budget 0 --param-a time_budget_ms=100 --param-b depth=2 --games 2)
expect_contains(time-budget "${MATCH_STDOUT}" "ms=100")

# 9) 分片合并：两个分片各自的组号都从 0 开始，块键必须带上种子，
#    否则 2 个块会被并成 1 个，块级区间的独立单元随之失真。
run_match_tool(shard-a 0
    --param-a depth=2 --param-b depth=2
    --layouts-a builtin:1 --layouts-b builtin:1
    --games 2 --seed 7 --csv match_cli_shard_a.csv)
run_match_tool(shard-b 0
    --param-a depth=2 --param-b depth=2
    --layouts-a builtin:1 --layouts-b builtin:1
    --games 2 --seed 9 --csv match_cli_shard_b.csv)
run_match_tool(shards 0 --report match_cli_shard_a.csv match_cli_shard_b.csv)
expect_contains(shards "${MATCH_STDOUT}" "对局=4")
expect_contains(shards "${MATCH_STDOUT}" "配对块: 2 块")

message(STATUS "match_cli: help, param validation, mirror self-play, CSV round-trip, layout/size/weights errors, shard merge")
