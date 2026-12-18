cmake_minimum_required(VERSION 3.20)
project(einstein_chess VERSION 1.0.0 LANGUAGES C CXX)

option(EINSTEIN_BUILD_GUI "Build the Qt6 GUI" ON)
option(EINSTEIN_BUILD_TESTS "Build regression tests" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# 只对项目自己的目标启用严格告警。第三方库单独编译。
add_library(einstein_warnings INTERFACE)
if(MSVC)
    target_compile_options(einstein_warnings INTERFACE
        /utf-8 /W4 /WX /permissive-
        "$<$<CONFIG:Debug>:/Od;/Zi>" $<$<NOT:$<CONFIG:Debug>>:/O2>)
else()
    target_compile_options(einstein_warnings INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Werror
        "$<$<CONFIG:Debug>:-Og;-g>" $<$<NOT:$<CONFIG:Debug>>:-O2>)
endif()

# 参数解析器只需头文件。使用文件路径的命令行程序还共用一个 UTF-8 入口。
add_library(einstein_parse INTERFACE)
target_include_directories(einstein_parse INTERFACE ${PROJECT_SOURCE_DIR}/src)
add_library(einstein_console OBJECT src/parse/console_main.cpp)
target_link_libraries(einstein_console PUBLIC einstein_parse PRIVATE einstein_warnings)
if(MINGW)
    target_link_options(einstein_console INTERFACE -municode)
endif()
add_subdirectory(third_party/sqlite)
add_subdirectory(src/core)
add_subdirectory(src/ai)
add_subdirectory(src/storage)

# 三个产品入口中，只有图形界面需要查找 Qt。
if(EINSTEIN_BUILD_GUI)
    add_subdirectory(third_party/miniaudio)
    add_subdirectory(src/ui/gui)
endif()
add_subdirectory(src/ui/cli)
add_subdirectory(src/ui/botzone)

# 开发工具也参与默认构建。部分测试会直接启动训练器和比赛程序。
add_subdirectory(tools)
add_subdirectory(benchmarks)
add_dependencies(einstein_botzone einstein_endgame_table)
add_dependencies(einstein_cli einstein_endgame_table)
add_dependencies(einstein_match einstein_endgame_table)
if(EINSTEIN_BUILD_GUI)
    add_dependencies(einstein_gui einstein_endgame_table)
endif()
if(EINSTEIN_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
