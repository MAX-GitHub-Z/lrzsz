# ============================================================================
#  lrzsz —— GNU Makefile（Linux / macOS / MSYS2 / 嵌入式交叉编译）
#
#  用法：
#    make                          # 本机静态库 + PC 例程（build/）
#    make test                     # 移植契约自检
#    make CROSS=arm-none-eabi- cross \
#         ARCH="-mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16"
#    make DEFS="-DLRZSZ_ENABLE_XMODEM=0 -DLRZSZ_ENABLE_DEBUG=0"
#    make clean
#
#  Windows 原生（MSVC）请用 CMake，或在 Visual Studio 工程里直接加入源文件。
# ============================================================================

CC     ?= cc
AR     ?= ar
ARCH   ?=
DEFS   ?=
CFLAGS ?= -Os

WARN := -Wall -Wextra -Wno-unused-parameter
STD  := -std=c99
INC  := -Iinc -Iport
ALL_CFLAGS = $(STD) $(WARN) $(CFLAGS) $(ARCH) $(DEFS) $(INC)

LIB_SRC  := src/lrzsz_util.c src/lrzsz_zmodem.c src/lrzsz_xmodem.c src/lrzsz_cli.c
LIB_OBJ  := $(patsubst src/%.c,build/%.o,$(LIB_SRC))
LIB      := build/liblrzsz.a

DEMO_SRC := examples/pc/pc_demo.c examples/pc/pc_port.c
DEMO_OBJ := $(patsubst examples/pc/%.c,build/pc_%.o,$(DEMO_SRC))
DEMO     := build/lrzsz_demo
LDLIBS   :=

# 交叉编译时只产出 .o/.a，不链接可执行文件
ifneq ($(CROSS),)
  TARGETS := lib
endif

UNAME_S := $(shell uname -s 2>/dev/null)
ifeq ($(OS),Windows_NT)
  DEMO   := build/lrzsz_demo.exe
  LDLIBS += -lws2_32
endif

.PHONY: all lib demo test cross clean
all: lib demo

lib: $(LIB)

$(LIB): $(LIB_OBJ)
	@mkdir -p build
	$(AR) rcs $@ $^

build/%.o: src/%.c
	@mkdir -p build
	$(CC) $(ALL_CFLAGS) -c $< -o $@

build/pc_%.o: examples/pc/%.c
	@mkdir -p build
	$(CC) $(ALL_CFLAGS) -c $< -o $@

demo: $(DEMO)

$(DEMO): $(DEMO_OBJ) $(LIB)
	$(CC) $(ARCH) -o $@ $(DEMO_OBJ) $(LIB) $(LDLIBS)

test: $(DEMO)
	./$(DEMO) --selftest build

# 用指定交叉编译器构建库目标文件；链接/启动文件交给芯片工程
cross: CC := $(CROSS)gcc
cross: AR := $(CROSS)ar
cross: lib
	@echo "cross build done: $(LIB)"

clean:
	rm -rf build
