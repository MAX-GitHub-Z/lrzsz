/* ============================================================================
 *  port_mem_example.c —— 最小移植示例（内存文件 + 空通道，仅演示契约）
 *
 *  这里用"内存文件 + 假通道"演示契约的边界：
 *    · 读/写/时基
 *    · READ 回长度、APPEND 回偏移、EXCL 拒绝已存在
 *    · 文件尾短读、失败关闭
 *  它不参与默认构建，只作阅读参考；可运行的 PC 移植见同目录 pc_port.c。
 * ========================================================================== */
#include <string.h>
#include "lrzsz_port.h"

#define FILE_MAX 65536

typedef struct
{
    char     path[64];
    uint8_t  buf[FILE_MAX];
    uint32_t len;
    uint32_t pos;
    uint8_t  writing;
    uint8_t  open;
} mem_file_t;

static mem_file_t g_file;      /* 同一时刻最多 1 读 + 1 写：示例只留 1 个 */
static uint32_t   g_tick;

/* ---------------- 通道 ---------------- */

/* 假通道：永远读不到数据。真实实现换成 UART/USB CDC 的读。 */
static uint32_t io_read(void *ctx, uint8_t *buf, uint32_t len, uint32_t timeout_ms)
{
    (void)ctx; (void)buf; (void)len; (void)timeout_ms;
    return 0U;
}

/* 真实实现里这里要把数据完整送出去（阻塞到写完）。 */
static void io_write(void *ctx, const uint8_t *buf, uint32_t len)
{
    (void)ctx; (void)buf; (void)len;
}

/* 毫秒时基：真实实现用 SysTick / xTaskGetTickCount。 */
static uint32_t tick(void *ctx)
{
    (void)ctx;
    return g_tick++;
}

/* ---------------- 文件 ---------------- */

static int32_t file_open(void *ctx, const char *path, uint8_t mode,
                         void **h, uint32_t *pos)
{
    (void)ctx;
    *pos = 0U;
    if ((path == NULL) || (strlen(path) >= sizeof(g_file.path)))
    {
        return -1;
    }

    if ((mode & LRZSZ_FILE_WRITE) != 0U)
    {
        if (((mode & LRZSZ_FILE_EXCL) != 0U) && (g_file.open != 0U) &&
            (strcmp(g_file.path, path) == 0))
        {
            return -1;                      /* -p/-E: 已存在 */
        }
        if ((mode & LRZSZ_FILE_APPEND) == 0U)
        {
            g_file.len = 0U;                /* 截断新建 */
        }
        else
        {
            *pos = g_file.len;              /* 续写偏移 */
        }
        g_file.pos = *pos;
        g_file.writing = 1U;
    }
    else
    {
        *pos = g_file.len;                  /* READ: 回传长度 */
        g_file.pos = 0U;
        g_file.writing = 0U;
    }

    (void)memcpy(g_file.path, path, strlen(path) + 1U);
    g_file.open = 1U;
    *h = &g_file;
    return 0;
}

static int32_t file_read(void *ctx, void *h, uint8_t *buf, uint32_t len, uint32_t *got)
{
    mem_file_t *f = (mem_file_t *)h;
    uint32_t n;

    (void)ctx;
    n = f->len - f->pos;
    if (n > len)
    {
        n = len;
    }
    memcpy(buf, &f->buf[f->pos], n);
    f->pos += n;
    *got = n;                               /* 只有到文件尾才会短读 */
    return 0;
}

static int32_t file_write(void *ctx, void *h, const uint8_t *buf, uint32_t len)
{
    mem_file_t *f = (mem_file_t *)h;

    (void)ctx;
    if ((f->pos + len) > FILE_MAX)
    {
        return -1;
    }
    memcpy(&f->buf[f->pos], buf, len);
    f->pos += len;
    if (f->pos > f->len)
    {
        f->len = f->pos;
    }
    return 0;
}

static void file_close(void *ctx, void *h, uint8_t ok)
{
    (void)ctx; (void)h; (void)ok;
    /* 失败时真实实现可在这里删除残缺文件 */
}

/* ---------------- 可选 ---------------- */

static int32_t file_seek(void *ctx, void *h, uint32_t pos)
{
    mem_file_t *f = (mem_file_t *)h;

    (void)ctx;
    if (pos > f->len)
    {
        return -1;
    }
    f->pos = pos;
    return 0;
}

static int32_t file_remove(void *ctx, const char *path)
{
    (void)ctx;
    if ((g_file.open != 0U) && (strcmp(g_file.path, path) == 0))
    {
        g_file.open = 0U;
        g_file.len = 0U;
    }
    return 0;
}

/* 裸机可给 NULL；RTOS 里换成 vTaskDelay(pdMS_TO_TICKS(1))。 */
static void yield(void *ctx)
{
    (void)ctx;
}

/* 收到的是完整一行（可能带 \r\n），原样输出即可；不给则完全静默。 */
static void puts_line(void *ctx, const char *line)
{
    (void)ctx;
    (void)line;
    /* 真实实现: printf("%s", line); 或 shell_printf("%s", line); */
}

/* ---------------- 移植表 ---------------- */
static const lrzsz_port_t k_port =
{
    NULL,
    io_read, io_write, tick,
    file_open, file_read, file_write, file_close,
    file_seek, file_remove, yield, puts_line
};

const lrzsz_port_t *lrzsz_port_get(void)
{
    return &k_port;
}
