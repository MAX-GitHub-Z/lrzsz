# ============================================================================
#  examples/mcu/stm32f103ze/Makefile —— STM32F103ZE 完整可烧录固件
#
#  底层: STM32F1 HAL（USART1 + 轮询 SDIO）+ FatFs R0.14b + lrzsz
#  产物: build/lrzsz_stm32f103ze.elf / .hex / .bin
#
#  用法（在仓库根或本目录）：
#    make -C examples/mcu/stm32f103ze
#    make -C examples/mcu/stm32f103ze flash   # ST-LINK_CLI 烧录（可选）
#    make -C examples/mcu/stm32f103ze clean
#
#  说明: 本机通常没有 GNU make（Windows 原生环境），可用 CMake 替代构建，
#  见同目录 CMakeLists.txt / README。
# ============================================================================

CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

ROOT    := ../../..
SDK     := ../sdk
FATFS   := ../fatfs

BUILD   := build
TARGET  := $(BUILD)/lrzsz_stm32f103ze

ARCH_FLAGS := -mcpu=cortex-m3 -mthumb
CFLAGS  := $(ARCH_FLAGS) -std=c99 -Os -g3 -Wall -Wextra -Wno-unused-parameter \
           -ffunction-sections -fdata-sections -fno-common \
           -DUSE_HAL_DRIVER -DSTM32F103xE
LDFLAGS := $(ARCH_FLAGS) -T ld/stm32f103ze.ld --specs=nano.specs --specs=nosys.specs \
           -Wl,--gc-sections -Wl,-Map=$(TARGET).map -Wl,--print-memory-usage

INCLUDES := \
  -Iinc \
  -I$(ROOT)/inc -I$(ROOT)/port \
  -I$(SDK)/CMSIS/Core/Include \
  -I$(SDK)/CMSIS/Device/ST/STM32F1xx/Include \
  -I$(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Inc \
  -I$(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Inc/Legacy \
  -I$(FATFS)/inc -I$(FATFS)/src

LRZSZ_SRC := \
  $(ROOT)/src/lrzsz_util.c \
  $(ROOT)/src/lrzsz_zmodem.c \
  $(ROOT)/src/lrzsz_xmodem.c \
  $(ROOT)/src/lrzsz_cli.c

HAL_SRC := \
  $(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal.c \
  $(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_cortex.c \
  $(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_rcc.c \
  $(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_rcc_ex.c \
  $(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_gpio.c \
  $(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_dma.c \
  $(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_uart.c \
  $(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_sd.c \
  $(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_ll_sdmmc.c \
  $(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_flash.c \
  $(SDK)/STM32/STM32F1xx/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_pwr.c

CMSIS_SRC := \
  $(SDK)/CMSIS/Device/ST/STM32F1xx/Source/Templates/system_stm32f1xx.c \
  $(SDK)/CMSIS/Device/ST/STM32F1xx/Source/Templates/gcc/startup_stm32f103xe.s

FATFS_SRC := \
  $(FATFS)/src/ff.c \
  $(FATFS)/src/ffunicode.c \
  $(FATFS)/src/diskio.c

APP_SRC := \
  src/main.c src/port.c src/usart.c src/sd.c src/clock.c src/syscalls.c

ALL_SRC := $(APP_SRC) $(LRZSZ_SRC) $(HAL_SRC) $(FATFS_SRC) $(CMSIS_SRC)

OBJS := $(patsubst %.s,%.o,$(addprefix $(BUILD)/,$(notdir $(ALL_SRC))))
VPATH := $(sort $(dir $(ALL_SRC)))

.PHONY: all size clean flash
all: size

$(BUILD):
	@mkdir -p $(BUILD)

$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

$(BUILD)/%.o: %.s | $(BUILD)
	$(CC) $(ARCH_FLAGS) -c $< -o $@

$(TARGET).elf: $(OBJS) ld/stm32f103ze.ld
	$(CC) $(OBJS) $(LDFLAGS) -o $@
	$(OBJCOPY) -O ihex $@ $(TARGET).hex
	$(OBJCOPY) -O binary $@ $(TARGET).bin

size: $(TARGET).elf
	$(SIZE) $<

flash: $(TARGET).bin
	ST-LINK_CLI.exe -c SWD -p $(TARGET).bin 0x08000000 -V -Rst

clean:
	rm -rf $(BUILD)
