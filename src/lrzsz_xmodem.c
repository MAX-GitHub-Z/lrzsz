/* ============================================================================
 *  lrzsz_xmodem.c —— XMODEM 与 YMODEM 协议核心(平台无关)
 *
 *  XMODEM(参考上游 lrzsz 0.12.21rc 的 lrz.c):
 *    接收(RX): 先发 'C' 请求 CRC 模式(发 NAK 请求校验和模式); 收 SOH/STX 块,
 *              ACK 确认, EOT 结束(回 ACK), CAN x2 取消。
 *    发送(SX): 等对端 'C'(CRC) 或 NAK(校验和) 起手; 逐块发送, 收 ACK 继续,
 *              NAK 重发, 超时重试; 成功后发 EOT。
 *
 *  YMODEM(参考上游 lrzsz 0.12.21rc 的 lrz.c/rbsb.c):
 *    XMODEM 的块格式 + 块 0 文件信息:
 *      块 0(128B): "name\0size modtime mode serial ...", 全 0 表示批量结束
 *      数据块    : 序号自 1 起, 128/1024 字节
 *      结束      : EOT(接收端回 ACK)
 *    接收支持批量(块 0 循环到全 0 块); 发送单文件 + 结束空块。
 *
 *  两者共用块级收发: 只要 XMODEM 或 YMODEM 有一个启用就编入。
 * ========================================================================== */
#include "lrzsz_internal.h"
#include <string.h>

/* 块级收发被 X/YMODEM 共用 */
#define SOH      0x01
#define STX      0x02
#define EOT      0x04
#define ACK      0x06
#define NAK      0x15
#define CAN      0x18
#define SUB      0x1A

#if LRZSZ_ENABLE_XMODEM || LRZSZ_ENABLE_YMODEM
#define LRZSZ_XM_BLOCK
#endif

/* ============================================================================
 *  块级收发(共用)
 * ========================================================================== */

#ifdef LRZSZ_XM_BLOCK
/* 连续 CAN 中止 */
static void send_cancel3(const lrzsz_io_t *io)
{
    static const uint8_t seq[3] = { CAN, CAN, CAN };

    lrzsz__put(io, seq, sizeof(seq));
}

/* 发一个起手字符: 'C'(CRC) / NAK(校验和), 连续 CAN 中止。 */
int32_t lrzsz__xmodem_start_rx(const lrzsz_io_t *io, uint8_t *use_crc,
                               uint32_t timeout_ms)
{
    uint32_t start = io->tick(io->ctx);
    uint8_t  want_crc = (uint8_t)((LRZSZ_XM_CRC != 0) || LRZSZ_OPT(LRZSZ_OPT_USE_CRC));

    lrzsz__set_state(LRZSZ_ST_HANDSHAKE);
    for (;;)
    {
        lrzsz__putc(io, (want_crc != 0U) ? 'C' : NAK);
        *use_crc = want_crc;

        /* 等一两字节再发一次, 避免把对端首块读成噪声 */
        {
            int32_t c = lrzsz__raw_byte(io, timeout_ms);

            if (c == CAN)
            {
                if (lrzsz__raw_byte(io, 100U) == CAN)
                {
                    return LRZSZ_CANCELLED;
                }
            }
            if (c == SOH || c == STX)
            {
                lrzsz__unget(c);
                return LRZSZ_OK;
            }
            if (c >= 0)
            {
                lrzsz__unget(c);
                return LRZSZ_OK;
            }
        }
        if ((io->tick(io->ctx) - start) >= LRZSZ_START_TIMEOUT_MS)
        {
            return LRZSZ_TIMEOUT;
        }
    }
}

/* 收一数据块。返回块长(128/1024), 或 LRZSZ_* 负值。block 缓冲需足够大。 */
int32_t lrzsz__xmodem_rx_block(const lrzsz_io_t *io, uint8_t *block,
                               uint32_t cap, uint8_t *seq, uint8_t use_crc,
                               uint32_t timeout_ms)
{
    int32_t c;
    uint8_t hdr;
    uint8_t seq_inv;
    uint32_t len;

    c = lrzsz__raw_byte(io, timeout_ms);
    if (c < 0)
    {
        return LRZSZ_TIMEOUT;
    }
    if (c == EOT)
    {
        return 0;
    }
    if (c == CAN)
    {
        if (lrzsz__raw_byte(io, 100U) == CAN)
        {
            return LRZSZ_CANCELLED;
        }
        return LRZSZ_ERR;
    }
    if (c != SOH && c != STX)
    {
        return LRZSZ_ERR;
    }
    hdr = (uint8_t)c;
    len = (hdr == STX) ? 1024U : 128U;
    if (len > cap)
    {
        return LRZSZ_ERR;
    }

    {
        int32_t s = lrzsz__raw_byte(io, timeout_ms);
        int32_t si = lrzsz__raw_byte(io, timeout_ms);
        if (s < 0 || si < 0)
        {
            return LRZSZ_TIMEOUT;
        }
        *seq = (uint8_t)s;
        seq_inv = (uint8_t)si;
    }
    if ((uint8_t)(*seq ^ seq_inv) != 0xFFU)
    {
        return LRZSZ_ERR;
    }

    for (uint32_t i = 0U; i < len; i++)
    {
        int32_t d = lrzsz__raw_byte(io, timeout_ms);
        if (d < 0)
        {
            return LRZSZ_TIMEOUT;
        }
        block[i] = (uint8_t)d;
    }

    if (use_crc != 0U)
    {
        int32_t hi = lrzsz__raw_byte(io, timeout_ms);
        int32_t lo = lrzsz__raw_byte(io, timeout_ms);
        uint16_t want;
        if (hi < 0 || lo < 0)
        {
            return LRZSZ_TIMEOUT;
        }
        want = (uint16_t)(((uint16_t)(hi & 0xFF) << 8) | (uint16_t)(lo & 0xFF));
        if (lrzsz__crc16(block, len) != want)
        {
            return LRZSZ_ERR;
        }
    }
    else
    {
        int32_t sum = lrzsz__raw_byte(io, timeout_ms);
        if (sum < 0)
        {
            return LRZSZ_TIMEOUT;
        }
        if (lrzsz__sum8(block, len) != (uint8_t)sum)
        {
            return LRZSZ_ERR;
        }
    }
    return (int32_t)len;
}


/* ---- 发送块级: YMODEM 复用 ---- */
int32_t lrzsz__xmodem_start_tx(const lrzsz_io_t *io, uint8_t *use_crc,
                               uint32_t timeout_ms)
{
    uint32_t start = io->tick(io->ctx);

    lrzsz__set_state(LRZSZ_ST_HANDSHAKE);
    for (;;)
    {
        int32_t c = lrzsz__raw_byte(io, timeout_ms);

        if (c == 'C')
        {
            *use_crc = 1U;
            return LRZSZ_OK;
        }
        if (c == NAK)
        {
            *use_crc = 0U;
            return LRZSZ_OK;
        }
        if (c == CAN)
        {
            return LRZSZ_CANCELLED;
        }
        if ((io->tick(io->ctx) - start) >= LRZSZ_START_TIMEOUT_MS)
        {
            return LRZSZ_TIMEOUT;
        }
        lrzsz__yield();
    }
}

/* 发一数据块: SOH/STX seq ~seq data crc/sum */
void lrzsz__xmodem_tx_block(const lrzsz_io_t *io, const uint8_t *block,
                            uint32_t len, uint8_t seq, uint8_t use_crc)
{
    uint8_t buf[3];
    uint16_t crc;

    buf[0] = (len == 1024U) ? STX : SOH;
    lrzsz__put(io, buf, 1U);
    buf[0] = seq;
    buf[1] = (uint8_t)(seq ^ 0xFFU);
    lrzsz__put(io, buf, 2U);
    lrzsz__put(io, block, len);

    if (use_crc != 0U)
    {
        crc = lrzsz__crc16(block, len);
        buf[0] = (uint8_t)(crc >> 8);
        buf[1] = (uint8_t)(crc & 0xFFU);
        lrzsz__put(io, buf, 2U);
    }
    else
    {
        buf[0] = lrzsz__sum8(block, len);
        lrzsz__put(io, buf, 1U);
    }
}

#endif /* LRZSZ_ENABLE_XMODEM || LRZSZ_ENABLE_YMODEM: 块级收发 */

#if LRZSZ_ENABLE_XMODEM

/* ============================================================================
 *  接收
 * ========================================================================== */
int32_t lrzsz__xmodem_receive(const lrzsz_io_t *io, const lrzsz_sink_t *sink,
                              lrzsz_stats_t *st)
{
    uint8_t  use_crc = 0U;
    uint8_t  seq = 0U;
    uint8_t  expect = 1U;
    uint32_t errors = 0U;
    uint32_t total = 0U;
    int32_t  rc;
    int32_t  len;

    if (st != NULL)
    {
        memset(st, 0, sizeof(*st));
    }
    
    rc = lrzsz__xmodem_start_rx(io, &use_crc, LRZSZ_TMO);
    if (rc != LRZSZ_OK)
    {
        lrzsz__set_state(LRZSZ_ST_ERROR);
        return rc;
    }

    if (sink->open(sink->ctx, LRZSZ_XM_NAME, 0U) != 0)
    {
        lrzsz__set_state(LRZSZ_ST_ERROR);
        return LRZSZ_IO_ERROR;
    }

    for (;;)
    {
        lrzsz__set_state(LRZSZ_ST_DATA);
        len = lrzsz__xmodem_rx_block(io, lrzsz__blk_buf, sizeof(lrzsz__blk_buf),
                                     &seq, use_crc, LRZSZ_TMO);
        if (len == 0)                        /* EOT */
        {
            lrzsz__putc(io, ACK);
            break;
        }
        if (len == LRZSZ_CANCELLED)
        {
            (void)sink->close(sink->ctx, 0U);
            if (st != NULL) { st->files_failed++; }
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return LRZSZ_CANCELLED;
        }
        if (len < 0)
        {
            if (++errors >= LRZSZ_MAXERR)
            {
                send_cancel3(io);
                (void)sink->close(sink->ctx, 0U);
                if (st != NULL) { st->files_failed++; }
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return (len == LRZSZ_TIMEOUT) ? LRZSZ_TIMEOUT : LRZSZ_ERR;
            }
            lrzsz__putc(io, NAK);
            if (st != NULL) { st->retries++; }
            continue;
        }

        /* 块序号校验: 期望 seq 才写入; 收到上一块(对端没看到我们的 ACK)
         * 只重发 ACK, 不重复写盘。其它序号视为失步。 */
        if (seq == (uint8_t)(expect - 1U))
        {
            lrzsz__putc(io, ACK);
            if (st != NULL) { st->retries++; }
            continue;
        }
        if (seq != expect)
        {
            if (++errors >= LRZSZ_MAXERR)
            {
                send_cancel3(io);
                (void)sink->close(sink->ctx, 0U);
                if (st != NULL) { st->files_failed++; }
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_ERR;
            }
            lrzsz__putc(io, NAK);
            if (st != NULL) { st->retries++; }
            continue;
        }
        expect = (uint8_t)(expect + 1U);

        /* XMODEM 没有长度字段, 末块补的 SUB 无法与真实数据区分, 按整块落盘
         * (与 lrzsz 一致)。需要精确长度请用 YMODEM/ZMODEM。 */

        if (sink->write(sink->ctx, lrzsz__blk_buf, (uint32_t)len) != 0)
        {
            send_cancel3(io);
            (void)sink->close(sink->ctx, 0U);
            if (st != NULL) { st->files_failed++; }
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return LRZSZ_IO_ERROR;
        }
        total += (uint32_t)len;
        if (st != NULL) { st->bytes += (uint32_t)len; }
        if (sink->progress != NULL)
        {
            sink->progress(sink->ctx, total, 0U);
        }
        errors = 0U;

        lrzsz__set_state(LRZSZ_ST_WAIT_ACK);
        lrzsz__putc(io, ACK);
    }

    if (sink->close(sink->ctx, 1U) != 0)
    {
        if (st != NULL) { st->files_failed++; }
        lrzsz__set_state(LRZSZ_ST_ERROR);
        return LRZSZ_IO_ERROR;
    }
    if (st != NULL) { st->files_ok++; }
    lrzsz__set_state(LRZSZ_ST_IDLE);
    return LRZSZ_OK;
}


/* ============================================================================
 *  发送
 * ========================================================================== */
int32_t lrzsz__xmodem_send(const lrzsz_io_t *io, const lrzsz_source_t *src,
                           const char *name, lrzsz_stats_t *st)
{
    uint8_t  use_crc = 1U;
    uint8_t  seq = 1U;
    uint32_t fsize = 0U;
    uint32_t sent = 0U;
    uint32_t blk = LRZSZ_BLKLEN(LRZSZ_XM_BLK);
    int32_t  rc;

    if (st != NULL)
    {
        memset(st, 0, sizeof(*st));
    }
        if (blk != 128U && blk != 1024U)
    {
        blk = 128U;
    }

    if (src->open(src->ctx, name, &fsize) != 0)
    {
        lrzsz__set_state(LRZSZ_ST_ERROR);
        return LRZSZ_IO_ERROR;
    }

    rc = lrzsz__xmodem_start_tx(io, &use_crc, LRZSZ_TMO);
    if (rc != LRZSZ_OK)
    {
        src->close(src->ctx);
        lrzsz__set_state(LRZSZ_ST_ERROR);
        return rc;
    }

    for (;;)
    {
        uint32_t want = blk;
        uint32_t got = 0U;

        lrzsz__set_state(LRZSZ_ST_DATA);
        if ((fsize != 0U) && ((sent + want) > fsize))
        {
            want = fsize - sent;
        }
        if (want != 0U)
        {
            if (src->read(src->ctx, lrzsz__blk_buf, want, &got) != 0)
            {
                src->close(src->ctx);
                send_cancel3(io);
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_IO_ERROR;
            }
        }
        if (got < blk)
        {
            memset(&lrzsz__blk_buf[got], SUB, blk - got);
        }

        {
            uint32_t retry = 0U;
            int32_t ack;

            for (;;)
            {
                lrzsz__set_state(LRZSZ_ST_WAIT_ACK);
                lrzsz__xmodem_tx_block(io, lrzsz__blk_buf, blk, seq, use_crc);
                ack = lrzsz__raw_byte(io, LRZSZ_TMO);
                if (ack == ACK)
                {
                    break;
                }
                if (ack == CAN)
                {
                    src->close(src->ctx);
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return LRZSZ_CANCELLED;
                }
                if (++retry >= LRZSZ_MAXERR)
                {
                    src->close(src->ctx);
                    send_cancel3(io);
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return (ack < 0) ? LRZSZ_TIMEOUT : LRZSZ_ERR;
                }
                if (st != NULL) { st->retries++; }
            }
        }

        if (got != 0U)
        {
            sent += got;
            if (st != NULL) { st->bytes += got; }
            if (src->progress != NULL)
            {
                src->progress(src->ctx, sent, fsize);
            }
        }
        else
        {
            break;
        }
        if ((fsize != 0U) && (sent >= fsize))
        {
            break;
        }
        seq = (uint8_t)(seq + 1U);
    }

    /* EOT: 最多重发 3 次直到 ACK */
    for (uint32_t i = 0U; i < 3U; i++)
    {
        int32_t ack;

        lrzsz__set_state(LRZSZ_ST_FIN);
        lrzsz__putc(io, EOT);
        ack = lrzsz__raw_byte(io, LRZSZ_TMO);
        if (ack == ACK)
        {
            break;
        }
    }

    src->close(src->ctx);
    if (st != NULL) { st->files_ok++; }
    lrzsz__set_state(LRZSZ_ST_IDLE);
    return LRZSZ_OK;
}


#endif /* LRZSZ_ENABLE_XMODEM */

#if LRZSZ_ENABLE_YMODEM

#define YM_BLK   LRZSZ_BLKLEN(((LRZSZ_YM_BLK == 1024) ? 1024U : 128U))

/* 块 0 载荷: 文件名 NUL 长度(十进制) 空格 模式 空格 ... */
static uint32_t ymodem_block0(char *buf, uint32_t cap, const char *name, uint32_t size)
{
    uint32_t nl = (uint32_t)strlen(name);
    uint32_t k = nl + 1U;

    if ((nl + 32U) >= cap)
    {
        return 0U;
    }
    memcpy(buf, name, nl);
    buf[nl] = '\0';
    k += lrzsz__fmt_u32(&buf[k], size);
    buf[k++] = ' ';
    buf[k++] = '0';          /* 修改时间 */
    buf[k++] = ' ';
    buf[k++] = '0';          /* 模式 */
    buf[k++] = ' ';
    buf[k++] = '0';          /* 序号 */
    buf[k++] = ' ';
    buf[k++] = '0';          /* 剩余文件数 */
    buf[k++] = ' ';
    k += lrzsz__fmt_u32(&buf[k], size);   /* 剩余字节数 */
    buf[k++] = ' ';
    buf[k++] = '0';          /* 类型 */
    return k;
}

/* 解析块 0。返回 0 = 批量结束(空块), 1 = 有文件名。 */
static uint8_t ymodem_parse_block0(const uint8_t *buf, uint32_t len,
                                   char *name, uint32_t name_cap, uint32_t *size)
{
    uint32_t i;

    name[0] = '\0';
    *size = 0U;
    if ((len == 0U) || (buf[0] == 0U))
    {
        return 0U;
    }
    for (i = 0U; (i < len) && ((i + 1U) < name_cap); i++)
    {
        if (buf[i] == 0U)
        {
            break;
        }
        name[i] = (char)buf[i];
    }
    name[i] = '\0';

    if (i < len)
    {
        uint32_t v = 0U;

        i++;
        while ((i < len) && (buf[i] >= (uint8_t)'0') && (buf[i] <= (uint8_t)'9'))
        {
            v = (v * 10U) + (uint32_t)(buf[i] - (uint8_t)'0');
            i++;
        }
        *size = v;
    }
    return 1U;
}

/* ============================================================================
 *  接收(可批量)
 * ========================================================================== */
int32_t lrzsz__ymodem_receive(const lrzsz_io_t *io, const lrzsz_sink_t *sink,
                              lrzsz_stats_t *st)
{
    uint8_t  use_crc = 0U;
    uint8_t  seq;
    int32_t  rc;
    int32_t  len;

    if (st != NULL)
    {
        memset(st, 0, sizeof(*st));
    }
    
    for (;;)
    {
        uint32_t fsize = 0U;
        const char *nm;
        uint32_t total = 0U;
        uint32_t errors = 0U;

        /* ---- 起手 + 块 0 ---- */
        rc = lrzsz__xmodem_start_rx(io, &use_crc, LRZSZ_TMO);
        if (rc != LRZSZ_OK)
        {
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return rc;
        }

        lrzsz__set_state(LRZSZ_ST_FILE_HDR);
        seq = 0U;
        len = lrzsz__xmodem_rx_block(io, lrzsz__blk_buf, sizeof(lrzsz__blk_buf),
                                     &seq, use_crc, LRZSZ_TMO);
        if (len == 0)                        /* 直接 EOT: 空会话 */
        {
            lrzsz__putc(io, ACK);
            break;
        }
        if (len < 0)
        {
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return (len == LRZSZ_TIMEOUT) ? LRZSZ_TIMEOUT : LRZSZ_ERR;
        }
        if (ymodem_parse_block0(lrzsz__blk_buf, (uint32_t)len,
                                lrzsz__name_buf, sizeof(lrzsz__name_buf), &fsize) == 0U)
        {
            lrzsz__putc(io, ACK);           /* 批量结束的空块 */
            break;
        }

        nm = lrzsz__basename(lrzsz__name_buf);
        if (nm[0] == '\0')
        {
            nm = "RECV.BIN";
        }
        if (sink->open(sink->ctx, nm, fsize) != 0)
        {
            send_cancel3(io);
            if (st != NULL) { st->files_failed++; }
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return LRZSZ_IO_ERROR;
        }
        lrzsz__putc(io, ACK);

        /* ---- 数据块 ---- */
        for (;;)
        {
            lrzsz__set_state(LRZSZ_ST_DATA);
            len = lrzsz__xmodem_rx_block(io, lrzsz__blk_buf, sizeof(lrzsz__blk_buf),
                                         &seq, use_crc, LRZSZ_TMO);
            if (len == 0)                    /* EOT */
            {
                lrzsz__putc(io, ACK);
                break;
            }
            if (len == LRZSZ_CANCELLED)
            {
                (void)sink->close(sink->ctx, 0U);
                if (st != NULL) { st->files_failed++; }
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_CANCELLED;
            }
            if (len < 0)
            {
                if (++errors >= LRZSZ_MAXERR)
                {
                    send_cancel3(io);
                    (void)sink->close(sink->ctx, 0U);
                    if (st != NULL) { st->files_failed++; }
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return (len == LRZSZ_TIMEOUT) ? LRZSZ_TIMEOUT : LRZSZ_ERR;
                }
                lrzsz__putc(io, NAK);
                if (st != NULL) { st->retries++; }
                continue;
            }

            {
                uint32_t w = (uint32_t)len;

                /* 最后一块用文件长度裁掉填充字节 */
                if ((fsize != 0U) && (total + w) > fsize)
                {
                    w = fsize - total;
                }
                if (w != 0U && sink->write(sink->ctx, lrzsz__blk_buf, w) != 0)
                {
                    send_cancel3(io);
                    (void)sink->close(sink->ctx, 0U);
                    if (st != NULL) { st->files_failed++; }
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return LRZSZ_IO_ERROR;
                }
                total += w;
                if (st != NULL) { st->bytes += w; }
                if (sink->progress != NULL)
                {
                    sink->progress(sink->ctx, total, fsize);
                }
            }
            errors = 0U;
            lrzsz__putc(io, ACK);
        }

        lrzsz__set_state(LRZSZ_ST_EOF);
        if (sink->close(sink->ctx, 1U) != 0)
        {
            if (st != NULL) { st->files_failed++; }
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return LRZSZ_IO_ERROR;
        }
        if (st != NULL) { st->files_ok++; }
        /* 回到循环开头等下一个文件的块 0 */
    }

    lrzsz__set_state(LRZSZ_ST_IDLE);
    return LRZSZ_OK;
}

/* ============================================================================
 *  发送(单文件 + 结束空块)
 * ========================================================================== */
int32_t lrzsz__ymodem_send(const lrzsz_io_t *io, const lrzsz_source_t *src,
                           const char *name, lrzsz_stats_t *st)
{
    uint8_t  use_crc = 1U;
    uint8_t  seq = 1U;
    uint32_t fsize = 0U;
    uint32_t sent = 0U;
    uint32_t nlen;
    int32_t  rc;

    if (st != NULL)
    {
        memset(st, 0, sizeof(*st));
    }
    
    if (src->open(src->ctx, name, &fsize) != 0)
    {
        lrzsz__set_state(LRZSZ_ST_ERROR);
        return LRZSZ_IO_ERROR;
    }

    rc = lrzsz__xmodem_start_tx(io, &use_crc, LRZSZ_TMO);
    if (rc != LRZSZ_OK)
    {
        src->close(src->ctx);
        lrzsz__set_state(LRZSZ_ST_ERROR);
        return rc;
    }

    /* ---- 块 0 ---- */
    lrzsz__set_state(LRZSZ_ST_FILE_HDR);
    nlen = ymodem_block0(lrzsz__name_buf, sizeof(lrzsz__name_buf),
                         lrzsz__basename(name), fsize);
    if (nlen == 0U)
    {
        src->close(src->ctx);
        send_cancel3(io);
        lrzsz__set_state(LRZSZ_ST_ERROR);
        return LRZSZ_ERR;
    }
    memset(&lrzsz__blk_buf[0], 0, 128U);
    memcpy(lrzsz__blk_buf, lrzsz__name_buf, nlen);
    {
        uint32_t retry = 0U;
        int32_t  ack;

        for (;;)
        {
            lrzsz__set_state(LRZSZ_ST_WAIT_ACK);
            lrzsz__xmodem_tx_block(io, lrzsz__blk_buf, 128U, 0U, use_crc);
            ack = lrzsz__raw_byte(io, LRZSZ_TMO);
            if (ack == ACK)
            {
                break;
            }
            if (ack == CAN)
            {
                src->close(src->ctx);
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_CANCELLED;
            }
            if (++retry >= LRZSZ_MAXERR)
            {
                src->close(src->ctx);
                send_cancel3(io);
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return (ack < 0) ? LRZSZ_TIMEOUT : LRZSZ_ERR;
            }
            if (st != NULL) { st->retries++; }
        }
    }

    /* 块 0 之后接收端再发 'C' 请求数据 */
    {
        int32_t c = lrzsz__raw_byte(io, LRZSZ_START_TIMEOUT_MS);

        if (c != 'C' && c != NAK)
        {
            src->close(src->ctx);
            send_cancel3(io);
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return (c < 0) ? LRZSZ_TIMEOUT : LRZSZ_ERR;
        }
    }

    /* ---- 数据块 ---- */
    for (;;)
    {
        uint32_t want = YM_BLK;
        uint32_t got = 0U;

        lrzsz__set_state(LRZSZ_ST_DATA);
        if ((fsize != 0U) && ((sent + want) > fsize))
        {
            want = fsize - sent;
        }
        if (want != 0U)
        {
            if (src->read(src->ctx, lrzsz__blk_buf, want, &got) != 0)
            {
                src->close(src->ctx);
                send_cancel3(io);
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_IO_ERROR;
            }
        }
        if (got == 0U && sent == 0U && fsize == 0U)
        {
            /* 空文件: 直接发 EOT */
            break;
        }
        if (got < YM_BLK)
        {
            memset(&lrzsz__blk_buf[got], SUB, YM_BLK - got);
        }

        {
            uint32_t retry = 0U;
            int32_t  ack;

            for (;;)
            {
                lrzsz__set_state(LRZSZ_ST_WAIT_ACK);
                lrzsz__xmodem_tx_block(io, lrzsz__blk_buf, YM_BLK, seq, use_crc);
                ack = lrzsz__raw_byte(io, LRZSZ_TMO);
                if (ack == ACK)
                {
                    break;
                }
                if (ack == CAN)
                {
                    src->close(src->ctx);
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return LRZSZ_CANCELLED;
                }
                if (++retry >= LRZSZ_MAXERR)
                {
                    src->close(src->ctx);
                    send_cancel3(io);
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return (ack < 0) ? LRZSZ_TIMEOUT : LRZSZ_ERR;
                }
                if (st != NULL) { st->retries++; }
            }
        }

        sent += got;
        if (st != NULL) { st->bytes += got; }
        if (src->progress != NULL)
        {
            src->progress(src->ctx, sent, fsize);
        }
        seq = (uint8_t)(seq + 1U);
        if ((fsize != 0U) && (sent >= fsize))
        {
            break;
        }
        if (fsize == 0U && got < YM_BLK && got < want)
        {
            break;
        }
    }

    /* ---- EOT ---- */
    lrzsz__set_state(LRZSZ_ST_FIN);
    for (uint32_t i = 0U; i < 3U; i++)
    {
        int32_t ack;

        lrzsz__putc(io, 0x04);
        ack = lrzsz__raw_byte(io, LRZSZ_TMO);
        if (ack == ACK)
        {
            break;
        }
    }

    /* 批量结束的空块 0 */
    {
        uint32_t retry = 0U;
        int32_t  ack;

        memset(lrzsz__blk_buf, 0, 128U);
        for (;;)
        {
            lrzsz__xmodem_tx_block(io, lrzsz__blk_buf, 128U, 0U, use_crc);
            ack = lrzsz__raw_byte(io, LRZSZ_TMO);
            if (ack == ACK || ack < 0)
            {
                break;
            }
            if (++retry >= 3U)
            {
                break;
            }
        }
    }

    src->close(src->ctx);
    if (st != NULL) { st->files_ok++; }
    lrzsz__set_state(LRZSZ_ST_IDLE);
    return LRZSZ_OK;
}

#endif /* LRZSZ_ENABLE_YMODEM */
