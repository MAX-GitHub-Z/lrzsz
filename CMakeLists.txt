cmake_minimum_required(VERSION 3.13)
project(lrzsz C)

# ============================================================================
#  lrzsz —— XMODEM / YMODEM / ZMODEM 文件传输组件
#
#  PC（Windows / Linux / macOS）与 Cortex-M 等交叉编译都走这一个文件。
#  常用用法：
#    cmake -S . -B build && cmake --build build && ctest --test-dir build
#    cmake -S . -B build -DLRZSZ_BUILD_EXAMPLES=OFF
#    # 交叉编译 Cortex-M3（工具链文件见 cmake/arm-none-eabi.cmake）
#    cmake -S . -B build-m3 -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake \
#          -DLRZSZ_BUILD_EXAMPLES=OFF -DCMAKE_BUILD_TYPE=MinSizeRel
#
#  裁剪宏（LRZSZ_ENABLE_*）通过 LRZSZ_DEFINES 统一传给库和例程，
#  保证例程看到的头文件与库一致。
# ============================================================================

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(LRZSZ_BUILD_EXAMPLES "Build the PC example (examples/pc)" ON)
option(LRZSZ_BUILD_TESTS    "Register the port selftest with CTest" ON)

# 一份裁剪/调参宏：修改这里或用 -DLRZSZ_DEFINES="..." 覆盖。
set(LRZSZ_DEFINES "" CACHE STRING
    "Extra -D macros for the library (e.g. LRZSZ_ENABLE_XMODEM=0)")

# ---- 源码 ----
add_library(lrzsz STATIC
    src/lrzsz_util.c
    src/lrzsz_zmodem.c
    src/lrzsz_xmodem.c
    src/lrzsz_cli.c)
target_include_directories(lrzsz
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/inc
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/port)
if(LRZSZ_DEFINES)
    target_compile_definitions(lrzsz PRIVATE ${LRZSZ_DEFINES})
endif()
target_compile_options(lrzsz PRIVATE
    $<$<OR:$<C_COMPILER_ID:GNU>,$<C_COMPILER_ID:Clang>>:-Wall -Wextra>
    $<$<C_COMPILER_ID:MSVC>:/W3>)
# 分段 + 链接期回收：MCU 工程里裁掉未引用的协议代码
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(lrzsz PRIVATE -ffunction-sections -fdata-sections)
endif()

# 让使用方只需 target_link_libraries(app PRIVATE lrzsz)，并继承同一份宏。
target_compile_definitions(lrzsz INTERFACE ${LRZSZ_DEFINES})
# 移植层需要 port/lrzsz_port.h 才能实现契约
target_include_directories(lrzsz INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/port)

# ---- 例程：PC 端 rz/sz ----
if(LRZSZ_BUILD_EXAMPLES AND NOT CMAKE_CROSSCOMPILING)
    add_executable(lrzsz_demo
        examples/pc/pc_demo.c
        examples/pc/pc_port.c)
    target_link_libraries(lrzsz_demo PRIVATE lrzsz)
    if(WIN32)
        target_link_libraries(lrzsz_demo PRIVATE ws2_32)
    endif()
endif()

# ---- 测试：移植契约自检 ----
if(LRZSZ_BUILD_TESTS AND TARGET lrzsz_demo)
    include(CTest)
    add_test(NAME port_selftest
             COMMAND lrzsz_demo --selftest ${CMAKE_CURRENT_BINARY_DIR})
endif()
