# Cortex-M 交叉编译工具链文件（GCC arm-none-eabi）
# 用法:
#   cmake -S . -B build-m3 -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake \
#         -DCMAKE_BUILD_TYPE=MinSizeRel -DLRZSZ_BUILD_EXAMPLES=OFF
# 按芯片改 CPU_FLAGS。这里只告诉 CMake 编译器，链接脚本/启动文件由你的工程提供。

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_AR arm-none-eabi-ar CACHE FILEPATH "")
set(CMAKE_RANLIB arm-none-eabi-ranlib CACHE FILEPATH "")

set(CPU_FLAGS "-mcpu=cortex-m3 -mthumb" CACHE STRING "Target CPU flags")
set(CMAKE_C_FLAGS_INIT "${CPU_FLAGS} -ffunction-sections -fdata-sections")

# 交叉环境里不尝试运行目标程序
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
