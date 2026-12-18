# 仓库自检。在 Git 工作区执行 cmake -P tools/check_repo.cmake，无需先构建。
cmake_minimum_required(VERSION 3.20)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# Git 决定检查范围。读取工作区文件，便于在提交前发现问题。
execute_process(
    COMMAND git -c core.quotepath=false -C "${root}" ls-files
    OUTPUT_VARIABLE files
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
)
string(REPLACE "\n" ";" files "${files}")
file(READ "${root}/docs/HISTORY.md" history)

# SEND_ERROR 使脚本最终以失败退出，同时让其他文件继续接受检查。
function(check_source path text)
    if(path MATCHES "\\.(h|hpp)$" AND NOT text MATCHES "(^|\n)[ \t]*#pragma[ \t]+once([ \t]|\n|$)")
        message(SEND_ERROR "${path} 缺少 #pragma once")
    endif()

    # 只检查代码注释中的审查编号。复现过程和报告来源留在 HISTORY 中。
    if(path MATCHES "\\.(cpp|hpp|h)$")
        set(comment "//|/[*]")
    else()
        set(comment "#")
    endif()
    if(text MATCHES "(${comment})([^\n]*[^a-zA-Z0-9_])?(P[0-9]+-[0-9]+|BUG-[0-9]+)")
        message(SEND_ERROR "${path} 注释含审查编号 ${CMAKE_MATCH_3}，请直接说明约束或原因")
    endif()

    # 测试可引用有含义的缺陷名，标题变动时检查引用是否仍有效。
    string(REGEX MATCHALL "`#[a-z][a-z0-9-]*`" references "${text}")
    foreach(ref IN LISTS references)
        string(FIND "${history}" "### ${ref} " position)
        if(position EQUAL -1)
            message(SEND_ERROR "${path} 在 HISTORY.md 中找不到 ${ref}")
        endif()
    endforeach()

    # parse 独立于游戏和界面。允许引用标准库以及同目录的头文件。
    if(path MATCHES "^src/parse/" AND
       text MATCHES "(^|\n)[ \t]*#[ \t]*include[ \t]+[<\"]([^>\"\n]*/[^>\"\n]*)[>\"]")
        message(SEND_ERROR "${path} 中的 ${CMAKE_MATCH_2} 超出 parse 模块的依赖范围")
    endif()
endfunction()

function(check_links path text)
    get_filename_component(directory "${root}/${path}" DIRECTORY)
    # 检查仓库内的相对路径。外部链接和页内标题交给阅读器处理。
    string(REGEX MATCHALL "\\[[^][\n]*\\]\\([^()\n]+\\)" links "${text}")
    foreach(link IN LISTS links)
        string(REGEX REPLACE "^\\[[^][\n]*\\]\\(|\\)$" "" target "${link}")
        if(target MATCHES "^([A-Za-z][A-Za-z0-9+.-]*:|#|//)")
            continue()
        endif()
        string(REGEX REPLACE "[#?].*$" "" target "${target}")
        if(NOT EXISTS "${directory}/${target}")
            message(SEND_ERROR "${path} 的链接目标不存在 ${target}")
        endif()
    endforeach()
endfunction()

foreach(path IN LISTS files)
    if(path MATCHES "^third_party/" OR path MATCHES "\\.(png|jpg|jpeg|gif|ico|mp3|wav|db|exe|dll|bin)$")
        continue()
    endif()
    set(file "${root}/${path}")
    file(READ "${file}" prefix LIMIT 3 HEX)
    if(prefix STREQUAL "efbbbf")
        message(SEND_ERROR "${path} 带 UTF-8 BOM")
    endif()
    file(READ "${file}" text)
    if(text MATCHES "\t| (\n|$)")
        message(SEND_ERROR "${path} 有制表符或行尾空白")
    endif()
    if(path MATCHES "\\.(cpp|hpp|h|cmake)$|(^|/)CMakeLists\\.txt$")
        check_source("${path}" "${text}")
    elseif(path MATCHES "\\.md$")
        check_links("${path}" "${text}")
    endif()
endforeach()
