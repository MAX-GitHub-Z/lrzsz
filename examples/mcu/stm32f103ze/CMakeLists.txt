cmake_minimum_required(VERSION 3.13)
project(lrzsz_stm32f103ze C ASM)

# STM32F103ZE 完整固件例程（HAL + FatFs + lrzsz）。
# 用法（仓库根目录）：
#   cmake -S examples/mcu/stm32f103ze -B build-mcu -G Ninja \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake \
#         -DLRZSZ_ROOT=${PWD}
#   cmake --build build-mcu
# 产物: build-mcu/lrzsz_stm32f103ze.elf/.hex/.bin

set(LRZSZ_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." CACHE PATH "lrzsz repo root")
get_filename_component(LRZSZ_ROOT "${LRZSZ_ROOT}" ABSOLUTE)
set(SDK  "${CMAKE_CURRENT_SOURCE_DIR}/../sdk")
set(FATFS "${CMAKE_CURRENT_SOURCE_DIR}/../fatfs")

add_executable(lrzsz_stm32f103ze
    src/main.c src/port.c src/usart.c src/sd.c src/clock.c src/syscalls.c
    ${LRZSZ_ROOT}/src/lrzsz_util.c
    ${LRZSZ_ROOT}/src/lrzsz_zmodem.c
    ${LRZSZ_ROOT}/src/lrzsz_xmodem.c
    ${LRZSZ_ROOT}/src/lrzsz_cli.c
    ${FATFS}/src/ff.c
    ${FATFS}/src/ffunicode.c
    ${FATFS}/src/diskio.c
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal.c
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_cortex.c
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_rcc.c
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_rcc_ex.c
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_gpio.c
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_dma.c
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_uart.c
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_sd.c
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_ll_sdmmc.c
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_flash.c
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_pwr.c
    ${SDK}/CMSIS/Device/ST/STM32F1xx/Source/Templates/system_stm32f1xx.c
    ${SDK}/CMSIS/Device/ST/STM32F1xx/Source/Templates/gcc/startup_stm32f103xe.s)

target_include_directories(lrzsz_stm32f103ze PRIVATE
    inc
    ${LRZSZ_ROOT}/inc
    ${LRZSZ_ROOT}/port
    ${SDK}/CMSIS/Core/Include
    ${SDK}/CMSIS/Device/ST/STM32F1xx/Include
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Inc
    ${SDK}/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Inc/Legacy
    ${FATFS}/inc
    ${FATFS}/src)

target_compile_definitions(lrzsz_stm32f103ze PRIVATE USE_HAL_DRIVER STM32F103xE)
target_compile_options(lrzsz_stm32f103ze PRIVATE
    -mcpu=cortex-m3 -mthumb -std=c99 -Os -g3 -Wall -Wextra -Wno-unused-parameter
    -ffunction-sections -fdata-sections -fno-common)

target_link_options(lrzsz_stm32f103ze PRIVATE
    -mcpu=cortex-m3 -mthumb
    -T ${CMAKE_CURRENT_SOURCE_DIR}/ld/stm32f103ze.ld
    --specs=nano.specs --specs=nosys.specs
    -Wl,--gc-sections -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/lrzsz_stm32f103ze.map
    -Wl,--print-memory-usage)

set_target_properties(lrzsz_stm32f103ze PROPERTIES
    OUTPUT_NAME lrzsz_stm32f103ze
    SUFFIX ".elf"
    ADDITIONAL_CLEAN_FILES "${CMAKE_CURRENT_BINARY_DIR}/lrzsz_stm32f103ze.hex;${CMAKE_CURRENT_BINARY_DIR}/lrzsz_stm32f103ze.bin")

add_custom_command(TARGET lrzsz_stm32f103ze POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:lrzsz_stm32f103ze>
            ${CMAKE_CURRENT_BINARY_DIR}/lrzsz_stm32f103ze.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:lrzsz_stm32f103ze>
            ${CMAKE_CURRENT_BINARY_DIR}/lrzsz_stm32f103ze.bin
    COMMENT "objcopy -> hex/bin")
