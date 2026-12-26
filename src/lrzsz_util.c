/* ============================================================================
 *  lrzsz_util.c —— 协议核心共享工具: CRC / 字节 IO / 状态机 / 参数 / 分发
 * ========================================================================== */
#include "lrzsz_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* 单次读取切片: 切片之间调用移植表的 yield 让出 CPU。 */
#define LRZSZ_SLICE_MS   10U

#if LRZSZ_ENABLE_DEBUG
static lrzsz_state_t s_state = LRZSZ_ST_IDLE;
#endif

uint8_t lrzsz__blk_buf[LRZSZ_BLK_BUF_SIZE];
char    lrzsz__name_buf[LRZSZ_ZM_NAME_MAX];
lrzsz_opts_t lrzsz__opt;
static uint32_t s_stop_tick;      /* -s 截止时刻(0 = 不限) */

static const lrzsz_port_t *s_port;

const lrzsz_port_t *lrzsz__port(void)
{
    if (s_port == NULL)
    {
        s_port = lrzsz_port_get();
    }
    return s_port;
}

void lrzsz__opt_apply(const lrzsz_opts_t *opt)
{
    memset(&lrzsz__opt, 0, sizeof(lrzsz__opt));
    if (opt != NULL)
    {
        lrzsz__opt = *opt;
    }
    if (LRZSZ_OPT(LRZSZ_OPT_NO_TIMEOUT))
    {
        lrzsz__opt.timeout_ms = 0x7FFFFFF0U;
    }
    if (lrzsz__opt.timeout_ms == 0U)
    {
        lrzsz__opt.timeout_ms = LRZSZ_BLK_TIMEOUT_MS;
    }
    s_stop_tick = 0U;
}

#if LRZSZ_ENABLE_DEBUG
/* ---- 输出: 格式化成一行再交给移植表 puts(没有 puts 就丢弃) ---- */
static void put_line(const char *fmt, va_list ap, uint8_t crlf)
{
    const lrzsz_port_t *p = lrzsz__port();
    char buf[128];

    if ((p == NULL) || (p->puts == NULL))
    {
        return;
    }
    (void)vsnprintf(buf, sizeof(buf), fmt, ap);
    if (crlf != 0U)
    {
        size_t n = strlen(buf);

        if ((n + 2U) < sizeof(buf))
        {
            buf[n]     = '\r';
            buf[n + 1] = '\n';
            buf[n + 2] = '\0';
        }
    }
    p->puts(p->ctx, buf);
}

void lrzsz__say(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    put_line(fmt, ap, 1U);
    va_end(ap);
}

void lrzsz__putf(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    put_line(fmt, ap, 0U);
    va_end(ap);
}

void lrzsz__set_state(lrzsz_state_t st)
{
    s_state = st;
}

lrzsz_state_t lrzsz_state_get(void)
{
    return s_state;
}
#endif /* LRZSZ_ENABLE_DEBUG */

const char *lrzsz_strerror(int32_t rc)
{
    switch (rc)
    {
        case LRZSZ_OK:            return "ok";
        case LRZSZ_ERR:           return "protocol/data error";
        case LRZSZ_TIMEOUT:       return "timeout";
        case LRZSZ_CANCELLED:     return "cancelled by peer";
        case LRZSZ_IO_ERROR:      return "file i/o error";
        case LRZSZ_INVALID_ARG:   return "invalid argument / protocol not built";
        default:                  return "error";
    }
}

/* ---------------- 字节 IO ---------------- */
int32_t lrzsz__getc(const lrzsz_io_t *io, uint32_t timeout_ms)
{
    uint8_t  b;
    uint32_t start;

    if (io->read(io->ctx, &b, 1U, LRZSZ_SLICE_MS) == 1U)
    {
        return (int32_t)b;
    }
    start = io->tick(io->ctx);
    if ((s_stop_tick == 0U) && (lrzsz__opt.stop_at_s != 0U))
    {
        s_stop_tick = start + (lrzsz__opt.stop_at_s * 1000U);
    }
    for (;;)
    {
        uint32_t now;

        if (io->read(io->ctx, &b, 1U, LRZSZ_SLICE_MS) == 1U)
        {
            return (int32_t)b;
        }
        now = io->tick(io->ctx);
        if ((now - start) >= timeout_ms)
        {
            return LRZSZ_TIMEOUT;
        }
        if ((s_stop_tick != 0U) && ((int32_t)(now - s_stop_tick) >= 0))
        {
            return LRZSZ_CANCELLED;   /* -s: 到达定时停止点 */
        }
        lrzsz__yield();
    }
}

void lrzsz__yield(void)
{
    const lrzsz_port_t *p = lrzsz__port();

    if ((p != NULL) && (p->yield != NULL))
    {
        p->yield(p->ctx);
    }
}

void lrzsz__put(const lrzsz_io_t *io, const uint8_t *buf, uint32_t len)
{
    if (len != 0U)
    {
        io->write(io->ctx, buf, len);
    }
}

void lrzsz__putc(const lrzsz_io_t *io, uint8_t c)
{
    lrzsz__put(io, &c, 1U);
}

/* ---------------- 回退字节 ---------------- */
static uint8_t s_unget_valid;
static uint8_t s_unget_byte;

void lrzsz__unget_reset(void)
{
    s_unget_valid = 0U;
}

void lrzsz__unget(int32_t c)
{
    s_unget_valid = 1U;
    s_unget_byte  = (uint8_t)(c & 0xFF);
}

int32_t lrzsz__raw_byte(const lrzsz_io_t *io, uint32_t timeout_ms)
{
    if (s_unget_valid != 0U)
    {
        s_unget_valid = 0U;
        return (int32_t)s_unget_byte;
    }
    return lrzsz__getc(io, timeout_ms);
}

/* ---------------- CRC-16/XMODEM ---------------- */
uint16_t lrzsz__crc16_update(uint16_t crc, uint8_t c)
{
    crc ^= (uint16_t)c << 8;
    for (uint8_t i = 0U; i < 8U; i++)
    {
        crc = ((crc & 0x8000U) != 0U) ? (uint16_t)((crc << 1) ^ 0x1021U)
                                      : (uint16_t)(crc << 1);
    }
    return crc;
}

uint16_t lrzsz__crc16(const uint8_t *buf, uint32_t len)
{
    uint16_t crc = 0U;

    for (uint32_t i = 0U; i < len; i++)
    {
        crc = lrzsz__crc16_update(crc, buf[i]);
    }
    return crc;
}

uint8_t lrzsz__sum8(const uint8_t *buf, uint32_t len)
{
    uint8_t sum = 0U;

    for (uint32_t i = 0U; i < len; i++)
    {
        sum = (uint8_t)(sum + buf[i]);
    }
    return sum;
}

/* ---------------- 杂项 ---------------- */
const char *lrzsz__basename(const char *name)
{
    const char *p = name;
    const char *last = name;

    while (*p != '\0')
    {
        if ((*p == '/') || (*p == '\\') || (*p == ':'))
        {
            last = p + 1U;
        }
        p++;
    }
    return last;
}

uint32_t lrzsz__fmt_u32(char *out, uint32_t v)
{
    char tmp[10];
    uint32_t n = 0U;
    uint32_t i = 0U;

    do
    {
        tmp[n++] = (char)('0' + (v % 10U));
        v /= 10U;
    } while (v != 0U);

    while (n != 0U)
    {
        out[i++] = tmp[--n];
    }
    return i;
}

/* ---------------- 协议分发 ---------------- */
int32_t lrzsz_receive(const lrzsz_io_t *io, const lrzsz_sink_t *sink,
                      lrzsz_proto_t proto, lrzsz_stats_t *st,
                      const lrzsz_opts_t *opt)
{
    if ((io == NULL) || (io->read == NULL) || (io->write == NULL) ||
        (io->tick == NULL) || (sink == NULL) || (sink->open == NULL) ||
        (sink->write == NULL) || (sink->close == NULL))
    {
        return LRZSZ_INVALID_ARG;
    }
    (void)st;   /* 全部协议裁掉时仍要能编译(-Werror) */

    lrzsz__opt_apply(opt);
    lrzsz__unget_reset();

    switch (proto)
    {
        case LRZSZ_PROTO_ZMODEM:
#if LRZSZ_ENABLE_ZMODEM
            return lrzsz__zmodem_receive(io, sink, st);
#else
            break;
#endif
        case LRZSZ_PROTO_XMODEM:
#if LRZSZ_ENABLE_XMODEM
            return lrzsz__xmodem_receive(io, sink, st);
#else
            break;
#endif
        case LRZSZ_PROTO_YMODEM:
#if LRZSZ_ENABLE_YMODEM
            return lrzsz__ymodem_receive(io, sink, st);
#else
            break;
#endif
        default:
            break;
    }
    return LRZSZ_INVALID_ARG;
}

int32_t lrzsz_send(const lrzsz_io_t *io, const lrzsz_source_t *src,
                   const char *name, lrzsz_proto_t proto,
                   lrzsz_stats_t *st, const lrzsz_opts_t *opt)
{
    if ((io == NULL) || (io->read == NULL) || (io->write == NULL) ||
        (io->tick == NULL) || (src == NULL) || (src->open == NULL) ||
        (src->read == NULL) || (src->close == NULL) || (name == NULL))
    {
        return LRZSZ_INVALID_ARG;
    }
    (void)st;   /* 全部协议裁掉时仍要能编译(-Werror) */

    lrzsz__opt_apply(opt);
    lrzsz__unget_reset();

    switch (proto)
    {
        case LRZSZ_PROTO_ZMODEM:
#if LRZSZ_ENABLE_ZMODEM
            return lrzsz__zmodem_send(io, src, name, st);
#else
            break;
#endif
        case LRZSZ_PROTO_XMODEM:
#if LRZSZ_ENABLE_XMODEM
            return lrzsz__xmodem_send(io, src, name, st);
#else
            break;
#endif
        case LRZSZ_PROTO_YMODEM:
#if LRZSZ_ENABLE_YMODEM
            return lrzsz__ymodem_send(io, src, name, st);
#else
            break;
#endif
        default:
            break;
    }
    return LRZSZ_INVALID_ARG;
}
