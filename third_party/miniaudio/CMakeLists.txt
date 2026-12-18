# 使用上游的 C 实现。音频从 Qt 资源直接解码，省去文件管理器和后台加载线程。
add_library(miniaudio STATIC miniaudio.c)
target_include_directories(miniaudio SYSTEM PUBLIC .)
target_compile_definitions(miniaudio PUBLIC MA_NO_RESOURCE_MANAGER MA_NO_ENCODING MA_NO_FLAC)

if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(miniaudio PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)
endif()
