/* ============================================================================
 *  port.c —— STM32F103ZE 例程对 lrzsz 移植契约的实现
 *
 *  通道: USART1 中断接收环形缓冲 + 阻塞发送（usart.c）
 *  时基: HAL_GetTick()（SysTick 1ms，clock.c）
 *  文件: FatFs R0.14b（examples/mcu/fatfs，磁盘层见 sd.c + diskio.c）
 *  契约见 port/lrzsz_port.h。
 * ========================================================================== */
#include "lrzsz_port.h"
#include "usart.h"
#include "ff.h"
#include "stm32f1xx_hal.h"
#include <string.h>

#define PORT_PATH_MAX   128U

typedef struct
{
    FIL     file;
    uint8_t used;
    uint8_t is_write;
    uint8_t append;
    char    path[PORT_PATH_MAX];
} file_t;

static file_t s_rx_file;
static file_t s_tx_file;

/* ============================================================================
 *  通道
 * ========================================================================== */
static uint32_t port_tick(void *ctx)
{
    (void)ctx;
    return HAL_GetTick();
}

static uint32_t port_read(void *ctx, uint8_t *buf, uint32_t len, uint32_t timeout_ms)
{
    uint32_t start = port_tick(ctx);
    uint32_t got;

    for (;;)
    {
        got = usart_rx_read(buf, len);
        if (got != 0U)
        {
            return got;
        }
        if ((port_tick(ctx) - start) >= timeout_ms)
        {
            return 0U;
        }
    }
}

static void port_write(void *ctx, const uint8_t *buf, uint32_t len)
{
    (void)ctx;
    usart_write(buf, len);              /* 阻塞到全部发出，满足契约 */
}

static void port_puts(void *ctx, const char *line)
{
    (void)ctx;
    usart_puts(line);
}

/* ============================================================================
 *  文件（FatFs）
 * ========================================================================== */
static int32_t port_file_open(void *ctx, const char *path, uint8_t mode,
                              void **h, uint32_t *pos)
{
    file_t *f;
    BYTE    flags;
    FRESULT fr;

    (void)ctx;
    if ((path == NULL) || (pos == NULL))
    {
        return -1;
    }
    *pos = 0U;
    if (strlen(path) >= PORT_PATH_MAX)
    {
        return -1;
    }

    if ((mode & LRZSZ_FILE_WRITE) != 0U)
    {
        f = &s_rx_file;
        f->is_write = 1U;
        f->append = (uint8_t)((mode & LRZSZ_FILE_APPEND) != 0U);
        if (f->append != 0U)
        {
            flags = FA_WRITE | FA_OPEN_APPEND;
        }
        else if ((mode & LRZSZ_FILE_EXCL) != 0U)
        {
            flags = FA_WRITE | FA_CREATE_NEW;
        }
        else
        {
            flags = FA_WRITE | FA_CREATE_ALWAYS;
        }
        fr = f_open(&f->file, path, flags);
        if (fr != FR_OK)
        {
            return -1;
        }
        if (f->append != 0U)
        {
            *pos = (uint32_t)f_size(&f->file);
        }
    }
    else
    {
        f = &s_tx_file;
        f->is_write = 0U;
        f->append = 0U;
        fr = f_open(&f->file, path, FA_READ);
        if (fr != FR_OK)
        {
            return -1;
        }
        *pos = (uint32_t)f_size(&f->file);
    }
    memcpy(f->path, path, strlen(path) + 1U);
    f->used = 1U;
    *h = f;
    return 0;
}

static int32_t port_file_read(void *ctx, void *h, uint8_t *buf, uint32_t len,
                              uint32_t *got)
{
    file_t *f = (file_t *)h;
    UINT    br = 0U;

    (void)ctx;
    if ((f == NULL) || (f->used == 0U))
    {
        return -1;
    }
    if (f_read(&f->file, buf, (UINT)len, &br) != FR_OK)
    {
        *got = 0U;
        return -1;
    }
    *got = (uint32_t)br;                /* FatFs 只在文件尾短读 */
    return 0;
}

static int32_t port_file_write(void *ctx, void *h, const uint8_t *buf, uint32_t len)
{
    file_t *f = (file_t *)h;
    UINT    bw = 0U;

    (void)ctx;
    if ((f == NULL) || (f->used == 0U))
    {
        return -1;
    }
    if ((f_write(&f->file, buf, (UINT)len, &bw) != FR_OK) || (bw != (UINT)len))
    {
        return -1;
    }
    return 0;
}

static void port_file_close(void *ctx, void *h, uint8_t ok)
{
    file_t *f = (file_t *)h;

    (void)ctx;
    if ((f == NULL) || (f->used == 0U))
    {
        return;
    }
    if ((ok == 0U) && (f->is_write != 0U) && (f->append == 0U))
    {
        (void)f_close(&f->file);
        (void)f_unlink(f->path);        /* 删残缺文件；APPEND 保留旧内容 */
    }
    else
    {
        (void)f_sync(&f->file);
        (void)f_close(&f->file);
    }
    f->used = 0U;
}

static int32_t port_file_seek(void *ctx, void *h, uint32_t pos)
{
    file_t *f = (file_t *)h;

    (void)ctx;
    if ((f == NULL) || (f->used == 0U))
    {
        return -1;
    }
    return (f_lseek(&f->file, (FSIZE_t)pos) == FR_OK) ? 0 : -1;
}

static int32_t port_file_remove(void *ctx, const char *path)
{
    (void)ctx;
    return (f_unlink(path) == FR_OK) ? 0 : -1;
}

/* ============================================================================
 *  移植表（裸机主循环，无需 yield）
 * ========================================================================== */
static const lrzsz_port_t k_port =
{
    NULL,
    port_read, port_write, port_tick,
    port_file_open, port_file_read, port_file_write, port_file_close,
    port_file_seek, port_file_remove, NULL, port_puts
};

const lrzsz_port_t *lrzsz_port_get(void)
{
    return &k_port;
}
