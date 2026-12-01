cmake_minimum_required(VERSION 3.16)
project(AgentSession LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

if(MINGW)
    add_compile_options(-O2 -Wall -Wextra -Wno-unused-parameter)
    add_link_options(-static -static-libgcc -static-libstdc++)
endif()

# 公共源码（main.cpp 之外的部分）
set(SB_COMMON
    src/json.cpp
    src/util.cpp
    src/adapters.cpp
    src/store.cpp
    src/http.cpp
    src/tui.cpp
)

# ---- 目标 1：控制台版 sessions.exe ----
# 有 cmd 窗口，方便看日志、排错
add_executable(sessions src/main.cpp ${SB_COMMON})
target_link_libraries(sessions PRIVATE ws2_32)

# ---- 目标 2：无窗口版 sessionsw.exe ----
# 双击不弹 cmd 窗口。WM 子系统 + wWinMain 入口。
add_executable(sessionsw src/main.cpp ${SB_COMMON})
target_link_libraries(sessionsw PRIVATE ws2_32)
target_compile_definitions(sessionsw PRIVATE SB_HEADLESS=1)
target_compile_options(sessionsw PRIVATE -municode)
set_target_properties(sessionsw PROPERTIES
    LINK_FLAGS "-mwindows -municode"
    OUTPUT_NAME "sessionsw"
)

# 把前端页面和启动脚本复制到构建目录，保证二进制能就近找到
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/web DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
