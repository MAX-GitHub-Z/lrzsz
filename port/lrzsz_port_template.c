/* ============================================================================
 *  lrzsz_port_template.c —— 移植模板（空实现，复制到你的工程后按 TO-DO 填写）
 *
 *  移植步骤
 *    1. 复制本文件到你的工程（建议改名为 lrzsz_port.c 或 <平台>_lrzsz.c）。
 *    2. 把每个函数体里的 "TO-DO" 换成你的平台实现，删掉本注释块。
 *    3. 在编译单元里确保本文件参与编译，且全工程只有一份 lrzsz_port_get()。
 *    4. 把组件源码加入构建（共 4 个 .c）：
 *         lrzsz_util.c    公共工具与协议分发
 *         lrzsz_zmodem.c  ZMODEM
 *         lrzsz_xmodem.c  XMODEM + YMODEM
 *         lrzsz_cli.c     命令解析 + 会话层
 *       并把 inc/（协议接口）与 port/（本文件所在的
 *       lrzsz_port.h：裁剪宏 + 移植契约）都加入 include 路径。
 *    5. 在你的 shell 里注册命令：命令名用 lrzsz_cmd_names[]，处理函数里
 *       调 lrzsz_cmd(argc, argv)。通道在调用 lrzsz_cmd 之前接好
 *       （例如先选好本次要用的串口/CDC 句柄，填进 g_ctx）。
 *
 *  组件调用顺序（便于理解每个回调何时被调用）
 *    lrzsz_cmd() → 解析选项 → 会话层(lrzsz_cli.c) → 协议核心
 *      · io_read / io_write / tick     每一次协议收发
 *      · file_open/file_*              每收到/发送一个文件
 *      · puts                          提示与统计（可为 NULL）
 *      · yield                         每次等数据切片之间（可为 NULL）
 *
 *  参考实现
 *    · 最简示例（真实文件 + TCP 通道，可直接编译）：examples/pc/pc_port.c
 *    · 嵌入式参考：把文件回调换成 FatFs/LittleFS，把通道换成 UART/USB CDC
 * ========================================================================== */
#include "lrzsz_port.h"

/* ---- 本平台的上下文：把你要用的句柄/状态放这里 ---- */
typedef struct
{
    void *io;       /* TO-DO: 你的串口 / USB CDC 句柄 */
} port_ctx_t;

static port_ctx_t g_ctx;

/* ============================================================================
 *  1. 传输通道（3 个必选）
 * ========================================================================== */

/* 读最多 len 字节，无数据时最多等 timeout_ms。
 * 返回实际读到的字节数；0 表示本次超时。不能返回负数。
 * 注意：这是非阻塞式契约——调用方会反复调用并自行计时。 */
static uint32_t io_read(void *ctx, uint8_t *buf, uint32_t len, uint32_t timeout_ms)
{
    (void)ctx;
    (void)buf;
    (void)len;
    (void)timeout_ms;
    /* TO-DO: 从你的通道读数据 */
    return 0U;
}

/* 写出全部 len 字节。必须阻塞到写完（或交给发送队列）才返回：
 * 协议层依赖"返回即已发出"的语义做流控。 */
static void io_write(void *ctx, const uint8_t *buf, uint32_t len)
{
    (void)ctx;
    (void)buf;
    (void)len;
    /* TO-DO: 写数据到你的通道（UART 发送 FIFO、CDC write 等） */
}

/* 毫秒时基，允许回绕（调用方用无符号差值比较）。
 * 裸机：SysTick 计数；RTOS：xTaskGetTickCount()*portTICK_PERIOD_MS。 */
static uint32_t tick(void *ctx)
{
    (void)ctx;
    return 0U;      /* TO-DO */
}

/* ============================================================================
 *  2. 文件（4 个必选）
 *
 *  mode 位见 lrzsz_port.h：
 *    LRZSZ_FILE_WRITE   打开供写入（不含以下位时 = 截断/新建）
 *    LRZSZ_FILE_READ    打开供读取
 *    LRZSZ_FILE_APPEND  追加到文件末尾（-+ 选项）
 *    LRZSZ_FILE_EXCL    仅新建，已存在返回 -1（-p/-E 选项）
 * ========================================================================== */

/* 打开文件。成功返回 0，并把句柄放入 *h。
 *   READ              : *pos = 文件长度（YMODEM 块 0 与进度需要）
 *   WRITE|APPEND      : *pos = 已有长度（写入从该位置继续）
 *   WRITE|APPEND      : *pos = 已有长度（不存在时新建），并打开在末尾
 *   其他              : *pos = 0
 * 注意：组件同一时刻最多只有 1 个读句柄 + 1 个写句柄，你不必支持并发。 */
static int32_t file_open(void *ctx, const char *path, uint8_t mode,
                         void **h, uint32_t *pos)
{
    (void)ctx;
    (void)path;
    (void)mode;
    (void)h;
    *pos = 0U;
    /* TO-DO: 按 mode 打开你的文件系统，回填 *h 与 *pos */
    return -1;
}

/* 顺序读。成功返回 0，*got = 实际读到的字节数（0 = 文件尾）。
 * 契约：只有到文件尾才允许短读，否则协议会提前判定 EOF。 */
static int32_t file_read(void *ctx, void *h, uint8_t *buf, uint32_t len, uint32_t *got)
{
    (void)ctx;
    (void)h;
    (void)buf;
    (void)len;
    *got = 0U;
    /* TO-DO */
    return -1;
}

/* 顺序追加写。必须全部写入才返回 0，部分写入视为失败。 */
static int32_t file_write(void *ctx, void *h, const uint8_t *buf, uint32_t len)
{
    (void)ctx;
    (void)h;
    (void)buf;
    (void)len;
    /* TO-DO */
    return -1;
}

/* 关闭。ok=1 表示传输成功，ok=0 表示失败：
 *   失败时调用方已不再需要该文件，你可以删除残缺文件
 *   （有 file_remove 时组件也会自己删；没有则在这里删更省事）。
 * h 可能是 NULL（例如 open 失败后的统一收尾），必须能安全处理。 */
static void file_close(void *ctx, void *h, uint8_t ok)
{
    (void)ctx;
    (void)h;
    (void)ok;
    /* TO-DO */
}

/* ============================================================================
 *  3. 可选（给 NULL 即自动降级；建议按需实现）
 * ========================================================================== */

/* 定位到 pos。不支持时给 NULL：ZMODEM 断点续传会退回从头发送。 */
static int32_t file_seek(void *ctx, void *h, uint32_t pos)
{
    (void)ctx;
    (void)h;
    (void)pos;
    return -1;
}

/* 删除文件。不给则 -D / -u 选项静默无效。 */
static int32_t file_remove(void *ctx, const char *path)
{
    (void)ctx;
    (void)path;
    return -1;
}

/* 等待期间让出 CPU。裸机可给 NULL；RTOS 填 vTaskDelay(1)，
 * 否则接收方在等主机数据时会占满一个任务的时间片。 */
static void yield(void *ctx)
{
    (void)ctx;
}

/* 一行提示（组件已附好 \r\n，你只管原样输出）。
 * 必须是线程安全的。不给则完全不输出。 */
static void puts_line(void *ctx, const char *line)
{
    (void)ctx;
    (void)line;
}

/* ============================================================================
 *  移植表
 * ========================================================================== */
static const lrzsz_port_t k_port =
{
    .ctx         = &g_ctx,
    .io_read     = io_read,
    .io_write    = io_write,
    .tick        = tick,
    .file_open   = file_open,
    .file_read   = file_read,
    .file_write  = file_write,
    .file_close  = file_close,
    .file_seek   = file_seek,      /* 不需要就写 NULL */
    .file_remove = file_remove,    /* 不需要就写 NULL */
    .yield       = yield,          /* 裸机可写 NULL */
    .puts        = puts_line       /* 不需要就写 NULL */
};

const lrzsz_port_t *lrzsz_port_get(void)
{
    return &k_port;
}
