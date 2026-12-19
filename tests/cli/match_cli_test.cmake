# 匹配工具用例：参数表、布阵来源、逐手耗时与 CSV 报告各覆盖一段可观察的行为。
#
# 用法：cmake -DEXE=<einstein_match> -P match_cli_test.cmake
#
# 用少量浅层对局验证工具，再用手工数据核算包含异常局的报告。

if(NOT DEFINED EXE)
    message(FATAL_ERROR "match_cli_test.cmake requires -DEXE=<path>")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../support/test_directory.cmake")

# 公共断言：把一次调用的输出落到父作用域，供各分支检查。
# 参数：case_name、期望退出码，其余参数原样传给 einstein_match。
function(run_match_tool case_name expected_code)
    execute_process(
        COMMAND "${EXE}" ${ARGN}
        WORKING_DIRECTORY "${work}"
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
run_match_tool(missing-report 2 --report -h)
expect_contains(missing-report "${MATCH_STDERR}" "--report 缺少值")
run_match_tool(report-help 0 --report first.csv -h)
expect_contains(report-help "${MATCH_STDOUT}" "--param-a")

run_match_tool(greedy 0 --games 2 --a greedy --search-b defense)
expect_contains(greedy "${MATCH_STDOUT}" "greedy")

# 2) 参数越界必须退出码 2，并在 stderr 里点出参数名与允许范围。
run_match_tool(bad-param 2 --param-a depth=-1 --param-b depth=2 --games 2)
expect_contains(bad-param "${MATCH_STDERR}" "depth")
expect_contains(bad-param "${MATCH_STDERR}" "超出范围")

run_match_tool(no-budget 2 --param-a depth=0 --games 2)
expect_contains(no-budget "${MATCH_STDERR}" "预算")
run_match_tool(no-depth-limit 0 --param-a depth=0 --param-a min_depth=4 --param-a node_budget=5000
    --param-b depth=2 --games 2)
expect_contains(no-depth-limit "${MATCH_STDOUT}" "id=4..*,nodes=5000")

run_match_tool(depth-order 2 --param-a depth=1 --param-a min_depth=2)
expect_contains(depth-order "${MATCH_STDERR}" "min_depth")
run_match_tool(graph-limit 2 --a graph --param-a max_nodes=2000001)
expect_contains(graph-limit "${MATCH_STDERR}" "max_nodes")
run_match_tool(bad-endgame 2 --param-a endgame=2)
expect_contains(bad-endgame "${MATCH_STDERR}" "endgame")
run_match_tool(random-endgame 2 --a random --param-a endgame=1)
expect_contains(random-endgame "${MATCH_STDERR}" "endgame")
run_match_tool(mixed 2 --report ignored.csv --games 2)
expect_contains(mixed "${MATCH_STDERR}" "--report")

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
file(READ "${work}/match_cli_self.csv" match_csv)
expect_contains(csv-spec "${match_csv}" "# spec:")
expect_contains(csv-layout-a "${match_csv}" "layout_a_id")
expect_contains(csv-layout-b "${match_csv}" "layout_b_id")
expect_contains(csv-moves "${match_csv}" "ms_moves")

run_match_tool(existing-csv 2 --games 2 --csv ./match_cli_self.csv)
expect_contains(existing-csv "${MATCH_STDERR}" "--csv 指定的路径已存在")
file(READ "${work}/match_cli_self.csv" after_rejection)
if(NOT after_rejection STREQUAL match_csv OR MATCH_STDOUT MATCHES "对局=")
    message(FATAL_ERROR "指定已有 CSV 时应在开赛前拒绝并保留原文件")
endif()

# 4) 重算一份文件，各局只计一次。重复传入相同数据时应拒绝合并。
run_match_tool(report 0 --report match_cli_self.csv)
expect_contains(report "${MATCH_STDOUT}" "报告模式")
expect_contains(report "${MATCH_STDOUT}" "对局=4")
expect_contains(report "${MATCH_STDOUT}" "异常=0")
run_match_tool(duplicate 1 --report match_cli_self.csv match_cli_self.csv)
expect_contains(duplicate "${MATCH_STDERR}" "种子重复")

# 5) 布阵文件里的非法行必须在开赛前被拦住，而不是跑出脏结果。
file(WRITE "${work}/match_cli_bad_layouts.txt" "1-2-3-4-5\n")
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

# 让命令行、权重加载器和 CSV 读写都经过同一组非 ASCII 路径。
set(model "评估 权重 ♞.bin")
configure_file("${CMAKE_CURRENT_LIST_DIR}/../../data/ntuple_einstein.bin" "${work}/${model}" COPYONLY)
file(SHA256 "${work}/${model}" before)
run_match_tool(csv-as-weights 2 --games 2 --eval-a ntuple --weights-a "${model}" --csv "./${model}")
expect_contains(csv-as-weights "${MATCH_STDERR}" "--csv 指定的路径已存在")
file(SHA256 "${work}/${model}" after)
if(NOT before STREQUAL after)
    message(FATAL_ERROR "输入权重被 CSV 改写")
endif()
string(ASCII 239 187 191 bom)
file(WRITE "${work}/布阵 ♞.txt" "${bom}1-2-3-4-5-6\r\n")
run_match_tool(weight-path 0 --games 2 --a search --param-a depth=1 --eval-a ntuple --weights-a "${model}"
    --b random --layouts-a "file:布阵 ♞.txt" --csv "结果 ♞.csv")
run_match_tool(csv-path 0 --report "结果 ♞.csv")
expect_contains(csv-path "${MATCH_STDOUT}" "+ntuple")
file(READ "${work}/结果 ♞.csv" unicode_csv)
file(WRITE "${work}/带标记.csv" "${bom}${unicode_csv}")
run_match_tool(csv-bom 0 --report "带标记.csv")
set(ENV{EINSTEIN_NTUPLE_WEIGHTS} "${work}/${model}")
run_match_tool(weight-env 0 --games 2 --param-a depth=1 --eval-a ntuple --b random)
expect_contains(weight-env "${MATCH_STDOUT}" "+ntuple")
unset(ENV{EINSTEIN_NTUPLE_WEIGHTS})
run_match_tool(missing-path 2 --eval-a ntuple --weights-a "不存在 ♞.bin")
expect_contains(missing-path "${MATCH_STDERR}" "不存在 ♞.bin")

# 8) 配置中应记录时间预算。是否真的用完预算取决于当次搜索。
run_match_tool(bad-time-budget 2 --param-a time_budget_ms=-1 --games 2)
expect_contains(bad-time-budget "${MATCH_STDERR}" "超出范围")
run_match_tool(time-budget 0 --param-a time_budget_ms=100 --param-b depth=2 --games 2)
expect_contains(time-budget "${MATCH_STDOUT}" "ms=100")

# 9) 两个分片都从组号 0 开始，种子不重叠时应统计成两组。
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

configure_file("${work}/match_cli_shard_b.csv" "${work}/--second.csv" COPYONLY)
run_match_tool(dashed 0 --report match_cli_shard_a.csv -- --second.csv)
expect_contains(dashed "${MATCH_STDOUT}" "对局=4")

# 查表开关属于各方的比赛配置，不能合并开关不同的分片。
set(quick --games 2 --param-a depth=2 --param-b depth=2)
run_match_tool(endgame 0 ${quick} --param-a endgame=0 --param-b endgame=1 --seed 30 --csv endgame.csv)
file(STRINGS "${work}/endgame.csv" endgame_spec LIMIT_COUNT 1)
expect_contains(endgame "${endgame_spec}" "a=search(depth=2)+race b=search(depth=2)+race+endgame4")
run_match_tool(different-endgames 1 --report match_cli_shard_a.csv endgame.csv)
expect_contains(different-endgames "${MATCH_STDERR}" "配置")

# 同一布阵编号在不同来源中可能指向不同排列。路径中有空格时也要能重读。
file(WRITE "${work}/other layouts.txt" "6-5-4-3-2-1\n")
run_match_tool(other-layout 0 ${quick} --seed 10 --layouts-a "file:other layouts.txt" --csv other.csv)
run_match_tool(merge-layouts 0 --report match_cli_shard_a.csv other.csv)
expect_contains(merge-layouts "${MATCH_STDOUT}" "布阵对: 2 组")
expect_contains(merge-layouts "${MATCH_STDOUT}" "6-5-4-3-2-1")

# 两个起始种子不同，但第一份已有种子 7 和 8。
run_match_tool(overlap 0 ${quick} --seed 8 --csv overlap.csv)
run_match_tool(overlap 1 --report match_cli_self.csv overlap.csv)
expect_contains(overlap "${MATCH_STDERR}" "种子重复")
# AI 种子不重复，但骰子种子与第一份文件的第二组相同。
file(READ "${work}/match_cli_shard_b.csv" separate)
string(REPLACE "seed=9 " "seed=9 dice_seed=8 " separate "${separate}")
string(REPLACE ",9,9," ",9,8," separate "${separate}")
file(WRITE "${work}/separate.csv" "${separate}")
run_match_tool(dice-overlap 1 --report match_cli_self.csv separate.csv)
expect_contains(dice-overlap "${MATCH_STDERR}" "骰子种子重复")
run_match_tool(other-player 0 --games 2 --a random --b random --seed 11 --csv player.csv)
run_match_tool(config 1 --report match_cli_self.csv player.csv)
expect_contains(config "${MATCH_STDERR}" "不一致")
run_match_tool(short 0 ${quick} --seed 12 --max-plies 1 --csv short.csv)
run_match_tool(limit 1 --report match_cli_self.csv short.csv)
expect_contains(limit "${MATCH_STDERR}" "不一致")
run_match_tool(draw 0 --report short.csv)
expect_contains(draw "${MATCH_STDOUT}" "和=2")
run_match_tool(rotate 0 --games 6 --a random --b random --layouts-a rand:2 --layouts-b all --csv rotate.csv)
run_match_tool(rotate-report 0 --report rotate.csv)

# 起点数量相同仍可能是两个不同局面，不能只比较数量。
foreach(die IN ITEMS 1 2)
    file(WRITE "${work}/起点 ♞.txt" "${bom}red;.,.,.,.,.,.,.,.,.,.,.,.,b6,.,.,.,.,.,r1,.,.,.,.,.,.;${die}\r\n")
    run_match_tool(start 0 ${quick} --seed ${die} --start-from "起点 ♞.txt" --csv start${die}.csv)
endforeach()
run_match_tool(start-roundtrip 0 --report start1.csv)
run_match_tool(start-conflict 1 --report start1.csv start2.csv)
expect_contains(start-conflict "${MATCH_STDERR}" "不一致")

# 蓝方从 (1,1) 一步进角，不能按普通开局的红先规则核对胜方。
set(blue ".,.,.,.,.,.,b1,.,.,.,.,.,r6,.,.,.,.,.,.,.,.,.,.,.,.")
file(WRITE "${work}/blue.txt" "blue;${blue};1\n")
run_match_tool(blue-start 0 ${quick} --start-from blue.txt --csv blue.csv)
run_match_tool(blue-report 0 --report blue.csv)
expect_contains(blue-report "${MATCH_STDOUT}" "平均手数=1.00")
file(WRITE "${work}/extra.txt" "# comment\nblue;${blue},;1\n")
run_match_tool(extra-comma 2 ${quick} --start-from extra.txt)
expect_contains(extra-comma "${MATCH_STDERR}" "extra.txt 第 2 行")

# 构造一个可手算的报告，第一组只有一局有效，第二组正常完成。
# 三局有效对局均在全局第六手由蓝方获胜。
string(REGEX MATCH "^[^\n]*\n[^\n]*\n" header "${match_csv}")
set(layout "0,1-2-3-4-5-6,0,1-2-3-4-5-6")
string(CONCAT sample "${header}"
    "0,0,7,7,r,${layout},d,2,1,\"91 92\"\n"
    "1,0,7,7,b,${layout},a,6,0,\"1 1 1 1 1 1\"\n"
    "2,1,8,8,r,${layout},b,6,0,\"2 2 2 2 2 2\"\n"
    "3,1,8,8,b,${layout},a,6,0,\"3 3 3 3 3 3\"\n")
file(WRITE "${work}/partial.csv" "${sample}")
run_match_tool(partial 1 --report partial.csv)
foreach(metric IN ITEMS "异常=1" "平均手数=6.00" "A 得分率=66.67%" "配对块: 1 块" "ms: n=18" "max=3.00")
    expect_contains(partial "${MATCH_STDOUT}" "${metric}")
endforeach()

# 多个布阵对时，单组的胜率和得分率也必须排除异常局。
run_match_tool(partial-groups 1 --report partial.csv other.csv)
if(NOT MATCH_STDOUT MATCHES "1-2-3-4-5-6 +1-2-3-4-5-6 +3 +66[.]67% +66[.]67%")
    message(FATAL_ERROR "异常局影响了布阵分组的统计\n${MATCH_STDOUT}")
endif()

function(reject_csv case_name old new)
    string(REPLACE "${old}" "${new}" broken "${sample}")
    file(WRITE "${work}/invalid.csv" "${broken}")
    run_match_tool("${case_name}" 1 --report invalid.csv)
    expect_contains("${case_name}" "${MATCH_STDERR}" "invalid.csv 第")
    if(ARGC GREATER 3)
        expect_contains("${case_name}" "${MATCH_STDERR}" "invalid.csv 第 ${ARGV3} 行")
    endif()
endfunction()
reject_csv(bad-header "ms_moves" "bad")
reject_csv(bad-winner ",b,6,0," ",x,6,0,")
reject_csv(wrong-turn ",d,2,1," ",a,2,0," 3)
reject_csv(wrong-id "${layout}" "1,6-5-4-3-2-1,0,1-2-3-4-5-6" 3)
reject_csv(wrong-order "${layout}" "0,1-2-3-4-5-6,0,6-5-4-3-2-1" 3)
reject_csv(zero-count "builtin:1" "builtin:0" 1)
reject_csv(large-count "builtin:1" "builtin:999" 1)
reject_csv(bad-side "0,0,7,7,r" "0,0,7,7,b")
reject_csv(bad-seed "seed=7 " "seed=7 dice_seed=10 ")
reject_csv(bad-seed-format "seed=7 " "seed=7 dice_seed=abc ")
reject_csv(bad-flag ",d,2,1," ",d,2,9,")
reject_csv(bad-layout "1-2-3-4-5-6" "1-1-3-4-5-6")
reject_csv(bad-pair "1,0,7,7,b,0,1-2" "1,0,7,7,b,0,2-1")
reject_csv(bad-time "91 92" "91 -1")
reject_csv(bad-count "91 92" "91")
reject_csv(bad-quote "\"91 92\"" "\"91 92")
reject_csv(truncated "3,1,8,8,b,${layout},a,6,0,\"3 3 3 3 3 3\"\n" "")

clean_test_directory()
