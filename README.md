# lrzsz —— XMODEM / YMODEM / ZMODEM 文件传输组件


一个与平台无关的可移植文件传输组件：实现 **XMODEM / YMODEM / ZMODEM** 三种协议
的收发，并附带与 `lrzsz-0.12.21rc` 对齐的 `rz/sz` 命令解析。串口、USB、文件
系统、打印等平台资源全部通过一张移植表接入，组件本身不 include 任何平台头文件。

- 只用 C99 与标准库，无动态内存、无递归、无浮点。
- 单文件流式收发，不缓存整个文件，文件多大都只占一个块的 RAM。
- 所有等待都按 10 ms 切片轮询并调用移植表的 `yield`，裸机与 RTOS 均可使用。
- 同一份源码可在 MCU（Cortex-M 等）与 PC（Windows / Linux / macOS）上编译。

## 1. 功能

| 类别 | 内容 |
|---|---|
| ZMODEM | 接收（`rz`）、发送（`sz`）、16 位 CRC、文件头带名字与长度、出错回 ZRPOS 重传、连接时 ZSINIT / ZCHALLENGE / ZFREECNT 应答、CAN 取消 |
| YMODEM | 接收（`rb`）、发送（`sb`）、128/1024 块、CRC16、块 0 带名字与长度 |
| XMODEM | 接收（`rx`）、发送（`sx`）、128/1024 块、CRC16 或校验和、自动识别对端起手字符 `C`/NAK |
| 命令解析 | `rz/rb/rx`、`sz/sb/sx`、`-h/--help`、`--version`、短选项组合（`-qyy`、`-t30`）、长选项（`--timeout=20`） |
| 文件选项 | `-p/-E` 改名保存、`-+` 追加、`-u` 发完删源、`-D` 收完丢弃、`-j` 丢弃对端路径、`-k/-4/-8/-9` 块长、`-t/-O/-B/-s` 超时与缓冲 |
| 编译裁剪 | 三种协议、调试/诊断内容均可单独关闭，关闭后实现与命令名一起消失 |
| 可选输出 | 移植层提供 `puts` 即可输出横幅、进度、统计；不提供则静默 |

不做的：断点续传（`-r` 解析后忽略，见 §7）、ASCII 转换（`-a` 按二进制传）、
时间戳比较（`-n/-N` 解析后忽略）、主机侧选项（syslog/tcp/串口配置，解析后忽略）。

## 2. 目录

```
lrzsz/
  CMakeLists.txt          CMake 构建（PC + 交叉编译）
  Makefile                GNU Make 构建（PC + 交叉编译）
  cmake/
    arm-none-eabi.cmake   Cortex-M 交叉编译工具链文件
  inc/
    lrzsz.h               公共接口：lrzsz_receive/lrzsz_send、参数、返回码、
                          以及 rz/sz 命令入口与命令名表
    lrzsz_internal.h      模块内部声明（CRC / 字节 IO / 状态机 / 分发）
  src/
    lrzsz_util.c          CRC、字节 IO、回退字节、状态机、参数、协议分发
    lrzsz_zmodem.c        ZMODEM 收发
    lrzsz_xmodem.c        XMODEM + YMODEM（两者共用块级收发）
    lrzsz_cli.c           命令解析 + 会话层（选项 → 文件回调 → 协议核心）
  port/
    lrzsz_port.h          移植契约 + 编译裁剪宏（唯一的移植头文件）
    lrzsz_port_template.c 移植模板（复制它填写本平台实现）
  examples/
    pc/
      pc_demo.c           PC 例程 main：--listen / --connect / --selftest
      pc_port.c           PC 移植层：TCP 通道 + 标准 C 库文件
      pc_port.h           例程自己的头文件
      port_mem_example.c  最小移植示例（内存文件 + 空通道，仅供阅读）
    mcu/
      sdk/                CMSIS / STM32F1 HAL / GD32 库（第三方，未改）
      fatfs/              FatFs R0.14b（磁盘回调绑定 bsp_sd.h）
      stm32f103ze/        STM32F103ZE 完整可烧录固件例程
        src/main.c        命令行（rz/sz/ls/rm/format/mount/help）
        src/port.c        移植层：USART1 + FatFs + SysTick
        src/usart.c       USART1 中断接收环形缓冲 + 阻塞发送
        src/sd.c          SDIO 块设备（HAL_SD 轮询，实现 bsp_sd.h）
        src/clock.c       72MHz 时钟配置 + SysTick_Handler
        src/syscalls.c    newlib 最小桩
        inc/              板级头（usart/bsp_sd）+ 裁剪后的 HAL 配置
        ld/               链接脚本（512K FLASH / 64K RAM）
        Makefile / CMakeLists.txt
```

YMODEM 是 XMODEM 的块格式扩展，两者共用块级收发；命令解析与会话层都是
“命令行层”，与协议核心无关。裁剪宏与移植契约放在 `port/`，因为改这两个
的人就是在做移植。

## 3. 编译

### 3.1 CMake（推荐）

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure     # 移植契约自检
```

产物：`build/liblrzsz.a`（或 MSVC 下 `lrzsz.lib`）与 PC 例程 `lrzsz_demo`。
CMake 的库目标会以 `INTERFACE` 方式导出 `inc/`、`port/` 头路径和裁剪宏，
自己的工程直接 `target_link_libraries(app PRIVATE lrzsz)` 即可。

常用选项：

| 选项 | 默认 | 说明 |
|---|---|---|
| `LRZSZ_BUILD_EXAMPLES` | `ON` | 构建 PC 例程（交叉编译时自动关闭） |
| `LRZSZ_BUILD_TESTS` | `ON` | 把移植自检注册进 CTest |
| `LRZSZ_DEFINES` | 空 | 传给库与例程的裁剪宏，如 `-DLRZSZ_ENABLE_XMODEM=0` |

交叉编译 Cortex-M：

```sh
cmake -S . -B build-m3 -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake \
      -DCMAKE_BUILD_TYPE=MinSizeRel \
      -DLRZSZ_BUILD_EXAMPLES=OFF
cmake --build build-m3
```

换芯片改 `cmake/arm-none-eabi.cmake` 里的 `CPU_FLAGS`（默认 `-mcpu=cortex-m3 -mthumb`），
链接脚本与启动文件仍由芯片工程提供。也可在命令行覆盖：

```sh
cmake -S . -B build-m4 -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake \
      -DCPU_FLAGS="-mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16" \
      -DLRZSZ_BUILD_EXAMPLES=OFF
```

### 3.2 GNU Make

```sh
make                        # 本机静态库 + PC 例程
make test                   # 移植契约自检
make clean
```

交叉编译（只产出目标文件与静态库，不链接可执行文件）：

```sh
make CROSS=arm-none-eabi- \
     ARCH="-mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16" \
     cross
```

裁剪与调参通过 `DEFS` 传入，也可改 `port/lrzsz_port.h`：

```sh
make DEFS="-DLRZSZ_ENABLE_XMODEM=0 -DLRZSZ_ENABLE_DEBUG=0"
```

Windows 原生请用 CMake（Visual Studio 生成器）或在 IDE 工程里直接加入源文件；
GNU Make 适用于 Linux / macOS / MSYS2 / WSL / 嵌入式工具链。

### 3.3 直接加入现有工程（Keil / IAR / 厂商 IDE）

1. 把 `inc/` 与 `port/` 加入 include 路径。
2. 编译 `src/` 下 4 个 `.c`。
3. 把本平台的移植实现加入工程（复制 `port/lrzsz_port_template.c` 开始写），
   保证全工程只有一份 `lrzsz_port_get()`。
4. 需要 `-ffunction-sections -fdata-sections` + 链接期回收（GCC）或
   `--split_sections`（ARMCC）时未被引用的协议代码会被回收，进一步减小体积。

### 3.4 PC 例程

`examples/pc` 用 TCP 当“串口线”、用标准 C 库读写真实文件，可以在没有硬件时
验证组件和移植契约。组件不可重入，因此收、发各开一个进程：

```sh
# 终端 A：接收，落地到 ./recv
./build/lrzsz_demo --listen 7000 rz ./recv

# 终端 B：发送（ZMODEM；也支持 rb/sb、rx/sx）
./build/lrzsz_demo --connect 127.0.0.1:7000 sz ./a.bin
```

接入自己的 MCU 工程时，把 `examples/pc/pc_port.c` 换成 UART/USB + 文件系统
实现，`pc_demo.c` 中的 `lrzsz_cmd()` 调用方式可直接照搬。

### 3.5 MCU 例程（STM32F103ZE，完整可烧录固件）

`examples/mcu/stm32f103ze` 调用仓库内 `examples/mcu/sdk/STM32` 的 HAL 与
`examples/mcu/fatfs` 的 FatFs，给出一个完整固件：USART1（PA9/PA10，115200 8N1）
命令行 + SD 卡（SDIO 1 位总线，PC8..PC12/PD2）文件传输。

```sh
# 需要 arm-none-eabi-gcc 10.x 与 CMake + Ninja（仓库根目录执行）
cmake -S examples/mcu/stm32f103ze -B build-mcu -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/arm-none-eabi.cmake" \
      -DLRZSZ_ROOT="$PWD"
cmake --build build-mcu
# 产物：build-mcu/lrzsz_stm32f103ze.elf / .hex / .bin
```

有 GNU make 的环境也可 `make -C examples/mcu/stm32f103ze`，`flash` 目标用
`ST-LINK_CLI.exe` 烧到 0x08000000。

上电后串口输出 `lrzsz STM32F103ZE demo`，输入 `help` 查看命令：

| 命令 | 说明 |
|---|---|
| `rz\|rb\|rx [opts] [dir]` | 板上接收，主机终端发 `sz/sb/sx <file>` |
| `sz\|sb\|sx [opts] <file>...` | 板上发送，主机终端发 `rz/rb/rx` |
| `ls [dir]` / `rm <file>` | 列目录（含大小）/ 删除文件 |
| `format` | 用 `f_mkfs` 格式化卡（清空全部数据） |
| `mount` | 重新挂载（插拔换卡后） |
| `help` / `reboot` | 帮助 / 软复位 |

移植层 `src/port.c` 的对接点：`io_read` 从 USART1 环形缓冲取字节（2048B，
`usart.c`），`io_write` 调 `HAL_UART_Transmit` 阻塞发完，`tick` 用
`HAL_GetTick()`，文件回调走 FatFs `f_open/f_read/f_write/f_close/f_lseek/f_unlink`，
失败关闭时删除残缺文件（APPEND 除外）。裸机主循环，`yield` 为 NULL。
换 BSP 时只需替换 `usart.c` 与 `sd.c`，`port.c` 与 `main.c` 基本不动。

## 4. 集成与命令

在 shell 里注册命令，命令名用 `lrzsz_cmd_names[]`（已按裁剪宏整理，NULL 结尾）：

```c
static int my_rz(uint8_t argc, char **argv)
{
    my_lrzsz_select_channel();      /* 传输前把通道接好，组件不感知通道类型 */
    return (int)lrzsz_cmd(argc, argv);
}
/* { "rz", my_rz, ... }, { "sz", my_sz, ... }, ... */
```

需要改输出方式时，覆盖弱符号 `lrzsz_cli_puts(const char *line)` 与
`lrzsz_cli_printf(const char *fmt, ...)`（默认经移植表 `puts`）。

不经过命令行、直接调用协议核心也可以：

```c
lrzsz_stats_t st;
lrzsz_receive(&io, &sink, LRZSZ_PROTO_ZMODEM, &st, NULL);   /* NULL = 全默认 */
lrzsz_send(&io, &src, "A.BIN", LRZSZ_PROTO_ZMODEM, &st, NULL);
```

命令与选项：

```
rz|rb|rx [options] [dir]      接收（ZMODEM / YMODEM / XMODEM），落地到 dir（缺省当前目录）
sz|sb|sx [options] <file>...  发送
-h, --help                    帮助
--version                     版本
```

| 选项 | 含义 | 行为 |
|---|---|---|
| `-b / -a` | 二进制 / ASCII | 接受，均按二进制传 |
| `-y` | 覆盖已存在 | 默认行为 |
| `-p / -E` | 保护已存在 | 已存在则存成 `name.1` … `name.9`，全占则跳过该文件 |
| `-+` | 追加 | 追加到已有文件末尾 |
| `-j` | 丢弃对端路径 | 只取文件名 |
| `-q` | 静默 | 只留最小输出 |
| `-v` | 详细 | 进度行（裁剪掉调试内容时不可用） |
| `-c` | XMODEM 用 CRC16 | 仅 XMODEM；缺省已优先 CRC |
| `-k`、`-8/-9` / `-4/-5` | 块长 1024 / 128 | 支持 |
| `-t N` | 单块超时 0.1 s | 支持 |
| `-O` | 不限时 | 支持 |
| `-B N` | 缓冲/单包上限 | 支持，受共享块缓冲上限约束 |
| `-s +N` | N 秒后停止 | 支持 |
| `-u` | 发送成功后删源文件 | 需移植表 `file_remove` |
| `-D` | 接收成功后删文件 | 需移植表 `file_remove` |
| `-e` | 转义控制字符 | ZMODEM 恒为转义模式，仅兼容 |
| `-f` | 完整路径 | 接受，只发 basename |
| `-r` / `-n` / `-N` | 续传 / 较新才收 | 解析后忽略（原因见 §7） |

选项按方向与协议过滤：发送端忽略 `-p/-E/-D/-j/-n/-N`；非 ZMODEM 忽略 `-e`；
非 XMODEM 忽略 `-c`。未知选项、缺参数、`rx` 给了多个目录都会打印错误与用法。

## 5. 移植

### 5.1 文件系统与通道都走同一张表

`lrzsz_port_t`（见 `port/lrzsz_port.h`）：

| 函数 | 必选 | 契约 |
|---|---|---|
| `io_read(ctx, buf, len, tmo)` | 是 | 非阻塞读，返回实得字节数，0 = 本次超时，不得返回负数 |
| `io_write(ctx, buf, len)` | 是 | 必须把全部字节交给发送通路后才返回 |
| `tick(ctx)` | 是 | 毫秒时基，允许回绕 |
| `file_open(ctx, path, mode, &h, &pos)` | 是 | 成功返回 0；`READ` 时 `*pos` = 文件长度；`WRITE\|APPEND` 时 `*pos` = 已有长度；`EXCL` 时已存在返回 -1 |
| `file_read(ctx, h, buf, len, &got)` | 是 | 顺序读，只有文件尾才允许短读 |
| `file_write(ctx, h, buf, len)` | 是 | 全部写入才算成功 |
| `file_close(ctx, h, ok)` | 是 | `h` 可能为 NULL；`ok=0` 时可删残缺文件 |
| `file_seek(ctx, h, pos)` | 否 | NULL = 不支持（发送端只用 ZRPOS 回 0，见 §7） |
| `file_remove(ctx, path)` | 否 | NULL = `-D/-u` 静默无效 |
| `yield(ctx)` | 否 | NULL = 不让出；RTOS 建议 `vTaskDelay(1)` |
| `puts(ctx, line)` | 否 | NULL = 不输出；字符串已带 `\r\n`，需线程安全 |

同一时刻最多 1 个读句柄 + 1 个写句柄，不必支持并发；组件不可重入。

### 5.2 移植步骤

1. 复制 `port/lrzsz_port_template.c` 到你的工程，按文件里的 TO-DO 填写。
2. 把 `inc/`、`port/` 加入 include 路径，编译 `src/*.c`；确保
   `lrzsz_port_get()` 在全部编译单元里只有一份。
3. 在 shell 里注册命令，传输前把本次通道（串口 / USB CDC / …）准备好。
4. 在 `port/lrzsz_port.h` 上半部分或编译时用 `-D` 关掉不需要的协议与调试内容。

### 5.3 宏定义裁剪

所有裁剪/调参宏都集中在 `port/lrzsz_port.h` 上半部分，均可通过编译期 `-D`
覆盖（头文件里每个宏都用 `#ifndef` 包裹），不必改源码。推荐用 `-D` 传入，
这样升级组件时不会冲突：

```sh
# CMake
cmake ... -DLRZSZ_DEFINES="-DLRZSZ_ENABLE_XMODEM=0 -DLRZSZ_ENABLE_DEBUG=0"
# Make
make DEFS="-DLRZSZ_ENABLE_XMODEM=0 -DLRZSZ_ENABLE_DEBUG=0"
# IDE / Keil / IAR：在工程的全局宏定义里加 LRZSZ_ENABLE_ZMODEM=0 等
```

**协议与调试裁剪**（关闭后对应实现与命令名一并消失，`lrzsz_cmd_names[]` 自动同步）：

| 宏 | 默认 | 说明 |
|---|---|---|
| `LRZSZ_ENABLE_ZMODEM` | `1` | 关 0 后 `rz/sz`、ZMODEM 收发全部移除 |
| `LRZSZ_ENABLE_XMODEM` | `1` | 关 0 后 `rx/sx` 移除 |
| `LRZSZ_ENABLE_YMODEM` | `1` | 关 0 后 `rb/sb` 移除 |
| `LRZSZ_ENABLE_DEBUG` | `1` | 关 0 移除状态机查询、`-v` 进度与内部提示（约省 0.3 KB），传输与命令解析不受影响 |

**调参类宏**（不裁剪代码，只改行为/资源）：

| 宏 | 默认 | 说明 |
|---|---|---|
| `LRZSZ_XM_BLK` | `128` | XMODEM 发送块长，128 或 1024 |
| `LRZSZ_XM_CRC` | `1` | XMODEM 1=优先 CRC16（起手 `C`），0=校验和（起手 NAK） |
| `LRZSZ_XM_NAME` | `"RECV.BIN"` | XMODEM 无文件名，接收时的落地名 |
| `LRZSZ_YM_BLK` | `1024` | YMODEM 发送块长 |
| `LRZSZ_BLK_BUF_SIZE` | `1024` | 三协议共用块缓冲大小；**不得小于 X/YMODEM 最大块长**（对端可发 1 KB 块）；调大 `LRZSZ_ZM_PKT` 时需同步调大 |
| `LRZSZ_ZM_PKT` | `1024` | ZMODEM 单个数据子包上限 |
| `LRZSZ_ZM_NAME_MAX` | `256` | ZFILE 文件名缓冲；省 RAM 的主要手段之一（按文件系统允许的名字长度下调） |
| `LRZSZ_BLK_TIMEOUT_MS` | `1000` | 单字节/单块等待上限（对应 `-t`） |
| `LRZSZ_START_TIMEOUT_MS` | `10000` | 等对端起手的总时长 |
| `LRZSZ_MAX_RETRY` | `10` | 单块重试上限 |
| `LRZSZ_MAX_ERRORS` | `20` | ZMODEM 连续错误上限 |
| `LRZSZ_ZM_WAIT_RINIT_MS` | `40000` | 等 ZRINIT/ZFILE 的总时长 |
| `LRZSZ_ZM_BUF_LEN` | `0` | ZRINIT 缓冲字段；**保持 0**（部分终端靠它自动拉起主机端 `rz`，填非 0 兼容性差，见 §7） |

裁剪对体积/RAM 的实际效果见 §6 的实测表：只留 ZMODEM 约 10.4 KB 代码，
RAM 固定约 1.6 KB（主要被 `LRZSZ_BLK_BUF_SIZE` + `LRZSZ_ZM_NAME_MAX` 占据）。

### 5.4 通道接入（MCU）

| 通道 | `io_read` | `io_write` | `tick` / `yield` |
|---|---|---|---|
| UART + 中断/FIFO | 从接收环形缓冲取字节，最多等 `timeout_ms` | 等发送 FIFO 有空间后逐字节/整块压入 | SysTick 毫秒计数 / 空实现 |
| UART + DMA | 查 DMA 完成计数并拷贝；未完成返回已得字节数（可为 0） | 启动 DMA 后等完成标志才返回 | 同上；RTOS 下单次让出 1 tick |
| USB CDC | 按端点接收回调累积到环形缓冲 | 阻塞到全部写入端点缓冲 | RTOS 时基 / `vTaskDelay(1)` |
| 文件/管道（PC） | `select` + `recv`/`read` | 循环写到全部写出 | `GetTickCount64` / `clock_gettime` |

`io_write` 不能“交出去就返回”：用中断/FIFO 发送时要等数据真正进队列，
否则帧会被截断。`io_read` 是轮询式契约，调用方会反复调用并自行计时。

### 5.5 对接文件系统

契约把路径当**不透明字符串**，打开语义用 mode 位表达，所以 FatFs、LittleFS、
SPIFFS、ext4 等都能直接实现；组件不调用 `stat`、`rename`、`mkdir`。
需要移植层自己保证的：

| 事项 | 要求 | 各 FS 提示 |
|---|---|---|
| 路径分隔符 | 组件用 `/` 拼接 `dir/name`；`dir` 以 `\` 结尾时也识别 | FatFs 两者都认；LittleFS/SPIFFS 只认 `/` |
| 目录 | 接收目录必须已存在，组件不建目录 | 需要时在 `file_open` 里按需 `mkdir` |
| 文件名 | 对端可能给 8.3 以外的名字、大小写混合 | FatFs 是否转 8.3 取决于 `_USE_LFN`；LittleFS/SPIFFS 区分大小写且名字长度受限 |
| 截断 | 无 `APPEND` 位时必须先截断/新建 | FatFs `FA_CREATE_ALWAYS`；LittleFS `LFS_O_TRUNC`；SPIFFS 用 `SPIFFS_open` 后 `SPIFFS_fremove` 再建 |
| 追加 | `APPEND` 位 = 打开后定位到末尾并回填已有长度 | FatFs `FA_OPEN_APPEND`；LittleFS `LFS_O_APPEND` |
| 仅新建 | `EXCL` 位 = 已存在必须失败 | FatFs `FA_CREATE_NEW`；LittleFS `LFS_O_EXCL` |
| 长度回传 | `READ`/`APPEND` 要能给出文件长度 | FatFs `f_size`；LittleFS `lfs_stat`；SPIFFS `SPIFFS_stat` |
| 短读 | 只有文件尾才允许短读，否则协议误判 EOF | 用一次 `f_read`/`lfs_file_read`/`SPIFFS_read` 即可 |
| 失败清理 | `ok=0` 时删除残缺文件最稳妥 | 也可依赖 `file_remove` 由组件调用 |
| 掉卡 | 传输中文件系统失效要返回 -1 | 组件会立即中止并回 CAN |

### 5.6 裸机与 RTOS

- 裸机：主循环里调用 `lrzsz_cmd()` 会阻塞到会话结束；`yield` 可为 NULL。
- RTOS：把会话放进一个任务，`yield` 填 `vTaskDelay(1)`（或等价让出），
  否则等待对端数据时会占满一个时间片。
- 命令打印与传输共用同一通道：传输期间避免穿插大量日志。

## 6. 资源占用

以下为 **arm-none-eabi-gcc 10.3、Cortex-M3、`-Os`、单文件 `.o` 求和**
（不含 libc 与移植层）的实测值，可直接用 `arm-none-eabi-size` 复核：

| 配置 | Code（.text） | 静态 RAM（.bss） |
|---|---|---|
| 三协议 + 调试内容 | 13960 | 1599 |
| 三协议，无调试 | 13413 | 1598 |
| 仅 ZMODEM，无调试 | 10448 | 1598 |
| 仅 XMODEM，无调试 | 7846 | 1598 |
| 仅 YMODEM，无调试 | 8406 | 1598 |
| XMODEM + YMODEM，无调试 | 9338 | 1598 |
| 三协议，Cortex-M0 无调试 | 13624 | 1599 |

- **RAM 约 1.6 KB**：块缓冲 1 KB（`LRZSZ_BLK_BUF_SIZE`）+ 文件名 256 B
  （`LRZSZ_ZM_NAME_MAX`）+ 会话层 280 B + 杂项。`LRZSZ_BLK_BUF_SIZE` 必须不小于
  X/YMODEM 的块长（对端可以发 1 KB 块），省 RAM 主要靠把 `LRZSZ_ZM_NAME_MAX`
  降到文件系统允许的名字长度、以及裁掉不用的协议。
- **栈**：`-fstack-usage` 下单函数最大 256 B（`lrzsz_cmd`），调用链最深处
  约 0.5 KB；建议至少预留 1 KB 栈。
- **优化等级**：`-Os` 或 `-Oz` 推荐。组件没有靠 `-O0` 才能工作的写法，
  但体积与速度都要求至少 `-Os`。GCC 加 `-ffunction-sections -fdata-sections`
  + 链接期 `--gc-sections` 还能再回收未引用的辅助函数。
- **依赖**：`string.h`（memcpy/memset/strlen/strcmp/strchr）、`stdio.h`
  （仅 `snprintf/vsnprintf`，输出用）、`stdlib.h`（`atoi`）。只调用协议核心、
  不注册命令时，命令解析与会话层的格式化输出不影响链接。

## 7. 限制与注意事项

1. **一次只能跑一个会话**：共享静态块缓冲与文件名缓冲，不可重入、不可并发。
   多任务环境需用互斥量串行化，或一次只允许一个任务发起传输。
2. **发送端一次一个文件**：`lrzsz_send()` 发完一个文件即结束会话；命令层接受
   多个文件名时也是逐文件独立握手。需要批量发送时请逐个文件调用，并确保
   对端重新进入接收状态。
3. **`LRZSZ_ZM_BUF_LEN` 默认保持 0**：ZRINIT 的缓冲字段部分终端会拿去自动拉起
   `rz`；留 0 只表达“不限”，兼容性最好。填非 0 前先用目标终端实测。
4. **不做断点续传**（`-r` 解析后忽略）：协议层发送时 `ZRPOS` 恒填 0，接收也总是
   从 0 开始请求，用不到已有偏移。把偏移接进 `file_open` 反而会让按 `APPEND`
   实现的移植层把旧内容留下、拼出新旧混杂的文件，因此不提供该语义。
5. **XMODEM 没有文件名**：接收落地名固定 `LRZSZ_XM_NAME`（默认 `RECV.BIN`）；
   末块按协议整块写入，文件尾可能有 0x1A 填充，需上层按长度裁剪。
6. **`-n/-N` 不生效**：移植表没有统一的时间/长度查询接口，按覆盖处理。
7. **取消**：主机发 CAN 时组件回 CAN 并删除残缺文件；`-s +N` 到点后主动中止。
8. **打印与传输共用通路**：传输期间避免穿插大量日志，否则会占用发送缓冲、拖慢握手。
9. 文件系统必须先挂载、接收目录必须已存在；两者不满足时命令直接报错，不进握手。
10. `io_write` 不能“交出去就返回”：用中断/FIFO 发送时要等数据真正进队列，否则帧会被截断。

